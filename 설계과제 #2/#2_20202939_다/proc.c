#include "types.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "mmu.h"
#include "x86.h"
#include "proc.h"
#include "spinlock.h"

#define AGING		250
#define NULL		0

// 각 우선순위별 큐 생성
struct proc* q0[NPROC];
struct proc* q1[NPROC];
struct proc* q2[NPROC];
struct proc* q3[NPROC];

// 각 큐 안에 있는 프로세스 개수
int c0 = -1;
int c1 = -1;
int c2 = -1;
int c3 = -1;

// 각 큐 별 타인퀀텀 시간
int timeQuantum[4] = {10, 20, 40, 80};

// ptable 구조체
struct {
  struct spinlock lock;
  struct proc proc[NPROC];
} ptable;

static struct proc *initproc;

int nextpid = 1;
extern void forkret(void);
extern void trapret(void);

static void wakeup1(void *chan);

void goDown(struct proc *p);

void
pinit(void)
{
  initlock(&ptable.lock, "ptable");
}

// Must be called with interrupts disabled
int
cpuid() {
  return mycpu()-cpus;
}

// Must be called with interrupts disabled to avoid the caller being
// rescheduled between reading lapicid and running through the loop.
struct cpu*
mycpu(void)
{
  int apicid, i;
  
  if(readeflags()&FL_IF)
    panic("mycpu called with interrupts enabled\n");
  
  apicid = lapicid();
  // APIC IDs are not guaranteed to be contiguous. Maybe we should have
  // a reverse map, or reserve a register to store &cpus[i].
  for (i = 0; i < ncpu; ++i) {
    if (cpus[i].apicid == apicid)
      return &cpus[i];
  }
  panic("unknown apicid\n");
}

// Disable interrupts so that we are not rescheduled
// while reading proc from the cpu structure
struct proc*
myproc(void) {
  struct cpu *c;
  struct proc *p;
  pushcli();
  c = mycpu();
  p = c->proc;
  popcli();
  return p;
}

//PAGEBREAK: 32
// Look in the process table for an UNUSED proc.
// If found, change state to EMBRYO and initialize
// state required to run in the kernel.
// Otherwise return 0.
static struct proc*
allocproc(void)
{
  struct proc *p;
  char *sp;

  acquire(&ptable.lock);

  for(p = ptable.proc; p < &ptable.proc[NPROC]; p++)
    if(p->state == UNUSED)
      goto found;
	
  if(nextpid < 4) {
	// 프로세스 초기화
	p->q_level = 3;
	p->cpu_burst = 0;
	p->cpu_wait = 0;
	p->io_wait_time = 0;
	p->end_time = -1;
	p->total_time = 0;

	// 순서에 맞는 큐에 추가
	c3++;
	q3[c3] = p;
  }
  else {
	// 프로세스 초기화
	p->q_level = 0;
	p->cpu_burst = 0;
	p->cpu_wait = 0;
	p->io_wait_time = 0;
	p->end_time = -1;
	p->total_time = 0;

	// 순서에 맞는 큐에 추가
	c0++;
	q0[c0] = p;
  }
  release(&ptable.lock);
  return 0;

found:
  p->state = EMBRYO;
  p->pid = nextpid++;
  
  if(nextpid < 4) {
	// 프로세스 초기화
	p->q_level = 3;
	p->cpu_burst = 0;
	p->cpu_wait = 0;
	p->io_wait_time = 0;
	p->end_time = -1;
	p->total_time = 0;

	// 순서에 맞는 큐에 추가
	c3++;
	q3[c3] = p;
  }
  else {
	// 프로세스 초기화
	p->q_level = 0;
	p->cpu_burst = 0;
	p->cpu_wait = 0;
	p->io_wait_time = 0;
	p->end_time = -1;
	p->total_time = 0;

	// 순서에 맞는 큐에 추가
	c0++;
	q0[c0] = p;
  }
  release(&ptable.lock);

  // Allocate kernel stack.
  if((p->kstack = kalloc()) == 0){
    p->state = UNUSED;
    return 0;
  }
  sp = p->kstack + KSTACKSIZE;

  // Leave room for trap frame.
  sp -= sizeof *p->tf;
  p->tf = (struct trapframe*)sp;

  // Set up new context to start executing at forkret,
  // which returns to trapret.
  sp -= 4;
  *(uint*)sp = (uint)trapret;

  sp -= sizeof *p->context;
  p->context = (struct context*)sp;
  memset(p->context, 0, sizeof *p->context);
  p->context->eip = (uint)forkret;

  return p;
}

//PAGEBREAK: 32
// Set up first user process. pid1
void
userinit(void)
{
  struct proc *p;
  extern char _binary_initcode_start[], _binary_initcode_size[];
  p = allocproc();
  initproc = p;
  if((p->pgdir = setupkvm()) == 0)
    panic("userinit: out of memory?");
  inituvm(p->pgdir, _binary_initcode_start, (int)_binary_initcode_size);
  p->sz = PGSIZE;
  memset(p->tf, 0, sizeof(*p->tf));
  p->tf->cs = (SEG_UCODE << 3) | DPL_USER;
  p->tf->ds = (SEG_UDATA << 3) | DPL_USER;
  p->tf->es = p->tf->ds;
  p->tf->ss = p->tf->ds;
  p->tf->eflags = FL_IF;
  p->tf->esp = PGSIZE;
  p->tf->eip = 0;  // beginning of initcode.S

  safestrcpy(p->name, "initcode", sizeof(p->name));
  p->cwd = namei("/");

  // this assignment to p->state lets other cores
  // run this process. the acquire forces the above
  // writes to be visible, and the lock is also needed
  // because the assignment might not be atomic.
  acquire(&ptable.lock);

  p->state = RUNNABLE;

  release(&ptable.lock);
}

// Grow current process's memory by n bytes.
// Return 0 on success, -1 on failure.
int
growproc(int n)
{
  uint sz;
  struct proc *curproc = myproc();

  sz = curproc->sz;
  if(n > 0){
    if((sz = allocuvm(curproc->pgdir, sz, sz + n)) == 0)
      return -1;
  } else if(n < 0){
    if((sz = deallocuvm(curproc->pgdir, sz, sz + n)) == 0)
      return -1;
  }
  curproc->sz = sz;
  switchuvm(curproc);
  return 0;
}

// Create a new process copying p as the parent.
// Sets up stack to return as if from system call.
// Caller must set state of returned proc to RUNNABLE.
int
fork(void)
{
  int i, pid;
  struct proc *np;	// new process?
  struct proc *curproc = myproc();
  // Allocate process.
  if((np = allocproc()) == 0)
	return -1;
  // 디버깅 태그가 있는 경우
#ifdef DEBUG
  if(np->pid > 3)
	  cprintf("PID: %d created\n", np->pid);
#endif

  // Copy process state from proc.
  // 현재 실행 프로세스(부모 프로세스)의 상태값 복사
  if((np->pgdir = copyuvm(curproc->pgdir, curproc->sz)) == 0){
    kfree(np->kstack);
    np->kstack = 0;
    np->state = UNUSED;
    return -1;
  }
  np->sz = curproc->sz;
  np->parent = curproc;		// 부모 proc 저장
  *np->tf = *curproc->tf;

  // Clear %eax so that fork returns 0 in the child.
  np->tf->eax = 0;

  for(i = 0; i < NOFILE; i++)
    if(curproc->ofile[i])
      np->ofile[i] = filedup(curproc->ofile[i]);
  np->cwd = idup(curproc->cwd);

  safestrcpy(np->name, curproc->name, sizeof(curproc->name));

  pid = np->pid;

  acquire(&ptable.lock);

  np->state = RUNNABLE;

  release(&ptable.lock);

  return pid;
}

// Exit the current process.  Does not return.
// An exited process remains in the zombie state
// until its parent calls wait() to find out it exited.
void
exit(void)
{
  struct proc *curproc = myproc();
  struct proc *p;
  int fd;
  if(curproc == initproc)
    panic("init exiting");
  // Close all open files.
  for(fd = 0; fd < NOFILE; fd++){
    if(curproc->ofile[fd]){
      fileclose(curproc->ofile[fd]);
      curproc->ofile[fd] = 0;
    }
  }
  begin_op();
  iput(curproc->cwd);
  end_op();
  curproc->cwd = 0;

  acquire(&ptable.lock);

  // Parent might be sleeping in wait().
  wakeup1(curproc->parent);

  // Pass abandoned children to init.
  for(p = ptable.proc; p < &ptable.proc[NPROC]; p++){
    if(p->parent == curproc){
      p->parent = initproc;
      if(p->state == ZOMBIE){
        wakeup1(initproc);
	  }
    }
  }

  // Jump into the scheduler, never to return.
  curproc->state = ZOMBIE;
  curproc->killed = 1;
  switch(curproc->q_level) {
	  case 0:
		  c0--;
		  break;
	  case 1:
		  c1--;
		  break;
	  case 2:
		  c2--;
		  break;
	  case 3:
		  c3--;
		  break;
  }
  sched();
  panic("zombie exit");
}

// Wait for a child process to exit and return its pid.
// Return -1 if this process has no children.
int
wait(void)
{
  struct proc *p;
  int havekids, pid;
  struct proc *curproc = myproc();

  acquire(&ptable.lock);

  for(;;){
    // Scan through table looking for exited children.
    havekids = 0;
    for(p = ptable.proc; p < &ptable.proc[NPROC]; p++){
      if(p->parent != curproc)
        continue;
      havekids = 1;
      if(p->state == ZOMBIE){
        // Found one.
        pid = p->pid;
        kfree(p->kstack);
        p->kstack = 0;
        freevm(p->pgdir);
        p->pid = 0;
        p->parent = 0;
        p->name[0] = 0;
        p->killed = 0;
        p->state = UNUSED;
        release(&ptable.lock);
        return pid;
      }
    }

    // No point waiting if we don't have any children.
    if(!havekids || curproc->killed){
      release(&ptable.lock);
      return -1;
    }

    // Wait for children to exit.  (See wakeup1 call in proc_exit.)
    sleep(curproc, &ptable.lock);  //DOC: wait-sleep
  }
}

// 프로세스를 하위 큐로 내리는 함수
void goDown(struct proc* p) {
	int level = p->q_level;
	int i;
	
	p->cpu_burst = 0;
	if(level == 3)
		return;
	else{
		p->q_level = level+1;
		p->io_wait_time = 0;
		p->cpu_wait = 0;
	}

	switch(level) {
		case 0:
			for(i = 0; i <= c0; i++) {
				if(q0[i] == p) {
					c1++;
					q1[c1] = p;
					for(int j = i; j < c0; j++) {
						q0[j] = q0[j+1];
					}
					q0[c0] = 0;
					c0--;
				}
			}
			break;
		case 1:
			for(i = 0; i <= c1; i++) {
				if(q1[i] == p) {
					c2++;
					q2[c2] = p;
					for(int j = i; j < c1; j++) {
						q1[j] = q1[j+1];
					}
					q1[c1] = 0;
					c1--;
				}
			}
			break;
		case 2:
			for(i = 0; i <= c2; i++) {
				if(q2[i] == p) {
					c3++;
					q3[c3] = p;
					for(int j = i; j < c2; j++) {
						q2[j] = q2[j+1];
					}
					q2[c2] = 0;
					c2--;
				}
			}
			break;
	}
}

//PAGEBREAK: 42
// Per-CPU process scheduler.
// Each CPU calls scheduler() after setting itself up.
// Scheduler never returns.  It loops, doing:
//  - choose a process to run
//  - swtch to start running that process




//PAGEBREAK: 42
// Per-CPU process scheduler.
// Each CPU calls scheduler() after setting itself up.
// Scheduler never returns.  It loops, doing:
//  - choose a process to run
//  - swtch to start running that process




//PAGEBREAK: 42
// Per-CPU process scheduler.
// Each CPU calls scheduler() after setting itself up.
// Scheduler never returns.  It loops, doing:
//  - choose a process to run
//  - swtch to start running that process
//  - eventually that process transfers control
//      via swtch back to the scheduler.
void
scheduler(void)
{
  struct proc *p = 0;
  struct cpu *cpu = mycpu();
  int i;

  cpu->proc = 0;	// proc 초기화
  
  for(;;){
    // Enable interrupts on this processor.
    sti();	// set interrupt flag <- 인터럽트 발생 허용
    // Loop over process table looking for process to run.

    acquire(&ptable.lock);

	// 0번째 큐 탐색
	for(i = c0; i >= 0; i--) {
		if(q0[i]->state != RUNNABLE)
			continue;
		if(p == 0) {
			p = q0[i];
		}
		else if(p->io_wait_time < q0[i]->io_wait_time) {
			p = q0[i];
		}
	}
	// 1번 큐 탐색
	for(i = c1; i >= 0; i--) {
		if(p != 0 && p->q_level < 1)
			break;

		if(q1[i]->state != RUNNABLE)
			continue;
		if(p == 0) {
			p = q1[i];
		}
		else if(p->io_wait_time < q1[i]->io_wait_time) {
			p = q1[i];
		}
	}
	// 2번 큐 탐색
	for(i = c2; i >= 0; i--) {
		if(p != 0 && p->q_level < 2)
			break;

		if(q2[i]->state != RUNNABLE)
			continue;
		if(p == 0) {
			p = q2[i];
		}
		else if(p->io_wait_time < q2[i]->io_wait_time) {
			p = q2[i];
		}
	}
	// 3번 큐 탐색
	for(i = c3; i >= 0; i--) {
		if(p != 0 && p->q_level < 3)
			break;

		if(q3[i]->state != RUNNABLE)
			continue;
		if(p == 0) {
			p = q3[i];
		}
		else if(i > 2 && p->io_wait_time < q3[i]->io_wait_time) {
			p = q3[i];
		}
	}
	// 적절한 proc를 못찾으면 다시 찾기
	if(p == 0) {
		release(&ptable.lock);
		continue;
	}
	
	// 큐 레벨의 타임 퀀텀만큼 RUNNABLE 큐 실행
	for(;;) {
		if(p->state != RUNNABLE)
			break;
		else
			p->state = RUNNING;

		cpu->proc = p;
		switchuvm(p);
		swtch(&cpu->scheduler, p->context);
		switchkvm();
		cpu->proc = 0;

		// 수행 완료인지 검사
		if(p->end_time == p->total_time) {
#ifdef DEBUG
			cprintf("PID: %d uses %d ticks in mlfq[%d], total(%d/%d)\n",
				p->pid, p->cpu_burst, p->q_level, p->total_time, p->end_time);
			cprintf("PID: %d, used %d ticks. terminated\n", p->pid, p->total_time);
#endif
			p->killed = 1;
			p->state = ZOMBIE;
			release(&ptable.lock);
			wakeup(p->parent);
			acquire(&ptable.lock);
			p = 0;
			break;
		}

		// 프로세스 실행 후 time quantum을 다 쓴 경우, goDown 호출
		if(p->cpu_burst >= timeQuantum[p->q_level]) {
			// 출력용으로 기존 cpu_burst, q_level 저장
#if DEBUG
			if(p->pid > 3) {
				cprintf("PID: %d uses %d ticks in mlfq[%d], total(%d/%d)\n",
					p->pid, p->cpu_burst, p->q_level, p->total_time, p->end_time);
			}
#endif
			goDown(p);
			break;
		}
	}
	p = 0;
	release(&ptable.lock);
  }
}

void
sched(void)
{
  int intena;
  struct proc *p = myproc();
  if(!holding(&ptable.lock))
    panic("sched ptable.lock");
  if(mycpu()->ncli != 1)
    panic("sched locks");
  if(p->state == RUNNING)
    panic("sched running");
  if(readeflags()&FL_IF)
    panic("sched interruptible");
  intena = mycpu()->intena;
  swtch(&p->context, mycpu()->scheduler);	// scheduler 함수로 제어 전달
  mycpu()->intena = intena;
}

// Give up the CPU for one scheduling round.
// 실행중인 프로세스를 반납하고 CPU가 다른 프로세스를 하도록 하는 함수.
// 현재 실행중인 프로세스를 RUNNABLE로 바꾸고 sched 함수 호출
void
yield(void)
{
  acquire(&ptable.lock);  //DOC: yieldlock
  myproc()->state = RUNNABLE;
  sched();
  release(&ptable.lock);
}

// A fork child's very first scheduling by scheduler()
// will swtch here.  "Return" to user space.
void
forkret(void)
{
  static int first = 1;
  // Still holding ptable.lock from scheduler.
  release(&ptable.lock);

  if (first) {
    // Some initialization functions must be run in the context
    // of a regular process (e.g., they call sleep), and thus cannot
    // be run from main().
    first = 0;
    iinit(ROOTDEV);
    initlog(ROOTDEV);
  }

  // Return to "caller", actually trapret (see allocproc).
}

// Atomically release lock and sleep on chan.
// Reacquires lock when awakened.
// 프로세스가 I/O 실행 시 호출된다.
// 실행중인 프로세스의 상태를 SLEEPING으로 변경 및 spinlock을 풀고 sched 함수를 호출한다.
void
sleep(void *chan, struct spinlock *lk)
{
  struct proc *p = myproc();
  
  if(p == 0)
    panic("sleep");

  if(lk == 0)
    panic("sleep without lk");

  // Must acquire ptable.lock in order to
  // change p->state and then call sched.
  // Once we hold ptable.lock, we can be
  // guaranteed that we won't miss any wakeup
  // (wakeup runs with ptable.lock locked),
  // so it's okay to release lk.
  if(lk != &ptable.lock){  //DOC: sleeplock0
    acquire(&ptable.lock);  //DOC: sleeplock1
    release(lk);
  }
  // Go to sleep.
  p->chan = chan;
  p->state = SLEEPING;

  sched();

  // Tidy up.
  p->chan = 0;

  // Reacquire original lock.
  if(lk != &ptable.lock){  //DOC: sleeplock2
    release(&ptable.lock);
    acquire(lk);
  }
}

//PAGEBREAK!
// Wake up all processes sleeping on chan.
// The ptable lock must be held.
// 각 큐 레벨에 맞게 프로세스 깨우기
static void
wakeup1(void *chan)
{
  struct proc *p;

  for(p = ptable.proc; p < &ptable.proc[NPROC]; p++) {
    if(p->state == SLEEPING && p->chan == chan) {
		p->state = RUNNABLE;
	}
  }
}

// Wake up all processes sleeping on chan.
// SLEEPING 중인 프로세서를 모두 RUNNABLE 상태로 변경하는 함수
void
wakeup(void *chan)
{
  acquire(&ptable.lock);
  wakeup1(chan);
  release(&ptable.lock);
}

// Kill the process with the given pid.
// Process won't exit until it returns
// to user space (see trap in trap.c).
// 해당 pid를 가진 프로세스의 killed 값을 1로 변경시키고, 해당 프로세스는 이후 죽는다.
int
kill(int pid)
{
  struct proc *p;

  acquire(&ptable.lock);
  for(p = ptable.proc; p < &ptable.proc[NPROC]; p++){
    if(p->pid == pid){
      p->killed = 1;
      // Wake process from sleep if necessary.
      if(p->state == SLEEPING)
        p->state = RUNNABLE;
      release(&ptable.lock);
      return 0;
    }
  }
  release(&ptable.lock);
  return -1;
}

//PAGEBREAK: 36
// Print a process listing to console.  For debugging.
// Runs when user types ^P on console.
// No lock to avoid wedging a stuck machine further.
void
procdump(void)
{
  static char *states[] = {
  [UNUSED]    "unused",
  [EMBRYO]    "embryo",	// 태아 상태? 이게 뭐지
  [SLEEPING]  "sleep ",
  [RUNNABLE]  "runble",
  [RUNNING]   "run   ",
  [ZOMBIE]    "zombie"
  };
  int i;
  struct proc *p;
  char *state;
  uint pc[10];

  for(p = ptable.proc; p < &ptable.proc[NPROC]; p++){
    if(p->state == UNUSED)
      continue;
    if(p->state >= 0 && p->state < NELEM(states) && states[p->state])
      state = states[p->state];
    else
      state = "???";
    cprintf("%d %s %s", p->pid, state, p->name);
    if(p->state == SLEEPING){
      getcallerpcs((uint*)p->context->ebp+2, pc);
      for(i=0; i<10 && pc[i] != 0; i++)
        cprintf(" %p", pc[i]);
    }
    cprintf("\n");
  }
}
