#include <linux/kernel.h>
#include <linux/syscalls.h>
#include <linux/mm.h>
#include <linux/mm_types.h>
#include <linux/sched.h>
#include <linux/sched/mm.h>
#include <linux/uaccess.h>
#include <linux/pagewalk.h>
#include <linux/pgtable.h>
#include <linux/highmem.h>
#include <linux/rmap.h>

struct addr_space_info {
	unsigned long num_vmas;
	unsigned long num_anon;
	unsigned long num_file;
	unsigned long num_w_and_x;
	unsigned long total_mapped;
	unsigned long total_resident;
	unsigned long largest_gap;
	unsigned long stack_size;
	unsigned long heap_size;
};

struct cow_info {
	unsigned long total_cow;
	unsigned long anon_cow;
	unsigned long file_cow;
	unsigned long total_writable;
	unsigned long num_cow_vmas;
	unsigned long cow_fault_count;
};

struct cow_walk_data {
	unsigned long total_cow;
	unsigned long anon_cow;
	unsigned long file_cow;
	unsigned long total_writable;
	bool vma_has_cow;
	unsigned long num_cow_vmas;
};

static int cow_pmd_entry(pmd_t *pmd, unsigned long addr,
			 unsigned long end, struct mm_walk *walk)
{
	struct cow_walk_data *data = walk->private;
	struct vm_area_struct *vma = walk->vma;
	spinlock_t *ptl;
	pte_t *ptep;
	bool is_anon;

	if (pmd_trans_huge(*pmd))
		return 0;

	ptep = pte_offset_map_lock(walk->mm, pmd, addr, &ptl);
	if (!ptep) {
		walk->action = ACTION_AGAIN;
		return 0;
	}

	is_anon = (vma->vm_file == NULL);

	for (; addr != end; ptep++, addr += PAGE_SIZE) {
		pte_t pte = ptep_get(ptep);
		struct page *page;
		struct folio *folio;
		int mapcount;

		if (!pte_present(pte))
			continue;

		data->total_writable++;

		if (pte_write(pte))
			continue;

		page = vm_normal_page(vma, addr, pte);
		if (!page)
			continue;

		if (is_zero_pfn(page_to_pfn(page)))
			continue;

		folio = page_folio(page);
		mapcount = folio_mapcount(folio);
		if (mapcount <= 1)
			continue;

		data->total_cow++;
		if (is_anon)
			data->anon_cow++;
		else
			data->file_cow++;
		data->vma_has_cow = true;
	}

	pte_unmap_unlock(ptep - 1, ptl);
	return 0;
}

static int cow_test_walk(unsigned long start, unsigned long end,
			 struct mm_walk *walk)
{
	struct cow_walk_data *data = walk->private;
	struct vm_area_struct *vma = walk->vma;

	data->vma_has_cow = false;

	if (!(vma->vm_flags & VM_WRITE))
		return 1;

	return 0;
}

static void cow_post_vma(struct mm_walk *walk)
{
	struct cow_walk_data *data = walk->private;

	if (data->vma_has_cow)
		data->num_cow_vmas++;
}

static const struct mm_walk_ops cow_walk_ops = {
	.pmd_entry	= cow_pmd_entry,
	.test_walk	= cow_test_walk,
	.post_vma	= cow_post_vma,
	.walk_lock	= PGWALK_RDLOCK,
};

SYSCALL_DEFINE2(cow_info, pid_t, pid,
		struct cow_info __user *, info)
{
	struct task_struct *task;
	struct mm_struct *mm;
	struct cow_walk_data data = {};
	struct cow_info kinfo = {};
	int ret = 0;

	if (pid < 0)
		return -EINVAL;

	if (pid == 0) {
		task = current;
		get_task_struct(task);
	} else {
		task = find_get_task_by_vpid(pid);
		if (!task)
			return -ESRCH;
	}

	mm = get_task_mm(task);

	kinfo.cow_fault_count = atomic_long_read(&task->cow_fault_count);

	put_task_struct(task);

	if (!mm)
		return -EINVAL;

	mmap_read_lock(mm);
	walk_page_range(mm, 0, ULONG_MAX, &cow_walk_ops, &data);
	mmap_read_unlock(mm);

	mmput(mm);

	kinfo.total_cow     = data.total_cow;
	kinfo.anon_cow      = data.anon_cow;
	kinfo.file_cow      = data.file_cow;
	kinfo.total_writable = data.total_writable;
	kinfo.num_cow_vmas  = data.num_cow_vmas;

	if (copy_to_user(info, &kinfo, sizeof(kinfo)))
		ret = -EFAULT;

	return ret;
}