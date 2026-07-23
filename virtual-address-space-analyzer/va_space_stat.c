#include <linux/kernel.h>
#include <linux/syscalls.h>
#include <linux/mm.h>
#include <linux/mm_types.h>
#include <linux/sched.h>
#include <linux/sched/mm.h>
#include <linux/uaccess.h>
#include <linux/pgtable.h>
#include <linux/highmem.h>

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

static unsigned long count_resident_pages(struct mm_struct *mm,
					  struct vm_area_struct *vma)
{
	unsigned long addr;
	unsigned long count = 0;
	pgd_t *pgd;
	p4d_t *p4d;
	pud_t *pud;
	pmd_t *pmd;
	pte_t *ptep;
	spinlock_t *ptl;

	for (addr = vma->vm_start; addr < vma->vm_end; addr += PAGE_SIZE) {
		pgd = pgd_offset(mm, addr);
		if (pgd_none_or_clear_bad(pgd))
			continue;

		p4d = p4d_offset(pgd, addr);
		if (p4d_none_or_clear_bad(p4d))
			continue;

		pud = pud_offset(p4d, addr);
		if (pud_none_or_clear_bad(pud))
			continue;

		pmd = pmd_offset(pud, addr);
		if (pmd_none_or_clear_bad(pmd))
			continue;

		if (pmd_trans_huge(*pmd))
			continue;

		ptep = pte_offset_map_lock(mm, pmd, addr, &ptl);
		if (!ptep)
			continue;

		if (pte_present(ptep_get(ptep)))
			count++;

		pte_unmap_unlock(ptep, ptl);
	}

	return count;
}

SYSCALL_DEFINE2(va_space_stat, pid_t, pid,
		struct addr_space_info __user *, info)
{
	struct task_struct *task;
	struct mm_struct *mm;
	struct vm_area_struct *vma;
	struct vma_iterator vmi;
	struct addr_space_info kinfo = {};
	unsigned long prev_end = 0;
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
	put_task_struct(task);

	if (!mm)
		return -EINVAL;

	mmap_read_lock(mm);

	vma_iter_init(&vmi, mm, 0);
	for_each_vma(vmi, vma) {
		if (kinfo.num_vmas > 0) {
			unsigned long gap = vma->vm_start - prev_end;

			if (gap > kinfo.largest_gap)
				kinfo.largest_gap = gap;
		}

		kinfo.num_vmas++;
		prev_end = vma->vm_end;

		if (vma->vm_file)
			kinfo.num_file++;
		else
			kinfo.num_anon++;

		if ((vma->vm_flags & VM_WRITE) && (vma->vm_flags & VM_EXEC))
			kinfo.num_w_and_x++;

		kinfo.total_mapped += vma->vm_end - vma->vm_start;
		kinfo.total_resident += count_resident_pages(mm, vma);

		if (mm->start_stack >= vma->vm_start &&
		    mm->start_stack < vma->vm_end)
			kinfo.stack_size = vma->vm_end - vma->vm_start;
	}

	kinfo.heap_size = mm->brk - mm->start_brk;

	mmap_read_unlock(mm);
	mmput(mm);

	if (copy_to_user(info, &kinfo, sizeof(kinfo)))
		ret = -EFAULT;

	return ret;
}