#include "types.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "mmu.h"
#include "proc.h"
#include "x86.h"
#include "traps.h"
#include "spinlock.h"

#define NULL	0
#define AGING	250

// Interrupt descriptor table (shared by all CPUs).
struct gatedesc idt[256];
extern uint vectors[];  // in vectors.S: array of 256 entry pointers
struct spinlock tickslock;
uint ticks;

extern struct proc* q0[NPROC];
extern struct proc* q1[NPROC];
extern struct proc* q2[NPROC];
extern struct proc* q3[NPROC];

extern int c0;
extern int c1;
extern int c2;
extern int c3;

void upTicks(struct proc *p);
void goUp(struct proc *p);

// 각 틱마다 프로세스 별 카운트를 증가시키는 함수
void upTicks(struct proc *p) {
    struct proc *q;
    int i;

    // 0번 큐
    for(i = 0; i <= c0; i++) {
        q = q0[i];
        if(q == p) {
            p->cpu_burst++;
            p->total_time++;
        }
        else if(q->state == SLEEPING) {
            q->io_wait_time++;
        }
        else if(q->state == RUNNABLE) {
            q->cpu_wait++;
        }
    }
    // 1번 큐
    for(i = 0; i <= c1; i++) {
        q = q1[i];
        if(q == p) {
            p->cpu_burst++;
            p->total_time++;
        }
        else if(q->state == SLEEPING) {
            q->io_wait_time++;
        }
        else if(q->state == RUNNABLE) {
            q->cpu_wait++;
            if(q->cpu_wait >= AGING) {
                goUp(q);
            }
        }
    }
    // 2번 큐
    for(i = 0; i <= c2; i++) {
        q = q2[i];
        if(q == p) {
            p->cpu_burst++;
            p->total_time++;
        }
        else if(q->state == SLEEPING) {
            q->io_wait_time++;
        }
        else if(q->state == RUNNABLE) {
            q->cpu_wait++;
            if(q->cpu_wait >= AGING)
                goUp(q);
        }
    }
    // 3번 큐
    for(i = 0; i <= c3; i++) {
        q = q3[i];
        if(q == p) {
            p->cpu_burst++;
            p->total_time++;
        }
        else if(q->state == SLEEPING) {
            q->io_wait_time++;
        }
        else if(q->state == RUNNABLE) {
            q->cpu_wait++;
            if(q->cpu_wait >= AGING)
                goUp(q);
        }
    }
}

// AGING 기능 함수
void goUp(struct proc* p) {
    int level = p->q_level;
    int i;

    // pid 3 이하 프로세스는 에이징 안함
    if(p->pid <=3 || level == 0) {
        return;
    }

    p->q_level = level-1;
    p->cpu_burst = 0;
    p->io_wait_time = 0;
    p->cpu_wait = 0;
 
#ifdef DEBUG
    cprintf("PID: %d Aging\n", p->pid);
#endif
 
    switch(level) {
        case 1:
            for(i = 0; i <= c1; i++) {
                if(q1[i] == p) {
                    c0++;
                    q0[c0] = p;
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
                    c1++;
                    q1[c1] = p;
                    for(int j = i; j < c2; j++) {
                        q2[j] = q2[j+1];
                    }
                    q2[c2] = 0;
                    c2--;
                }
            }
            break;
        case 3:
            for(i = 0; i <= c3; i++) {
                if(q3[i] == p) {
                    c2++;
                    q2[c2] = p;
                    for(int j = i; j < c3; j++) {
                        q3[j] = q3[j+1];
                    }
                    q3[c3] = 0;
                    c3--;
                }
            }
            break;
    }
}

void
tvinit(void)
{
  int i;

  for(i = 0; i < 256; i++)
    SETGATE(idt[i], 0, SEG_KCODE<<3, vectors[i], 0);
  SETGATE(idt[T_SYSCALL], 1, SEG_KCODE<<3, vectors[T_SYSCALL], DPL_USER);

  initlock(&tickslock, "time");
}

void
idtinit(void)
{
  lidt(idt, sizeof(idt));
}

//PAGEBREAK: 41
void
trap(struct trapframe *tf)
{
  // 시스템 콜 호출인 경우
  if(tf->trapno == T_SYSCALL){
    if(myproc()->killed)	// killed 값이 1이면 exit
      exit();
    myproc()->tf = tf;
    syscall();				// 시스템콜 함수 처리
    if(myproc()->killed)	// 시스템콜 함수 처리 후 kill된 상태인지 다시 검사
      exit();
    return;
  }
  
  switch(tf->trapno){
  case T_IRQ0 + IRQ_TIMER:	// 타이머 인터럽트인 경우(매 1tick마다 발생)
	  if(cpuid() == 0){
		  acquire(&tickslock);
		  ticks++;
		  wakeup(&ticks);		// ticks 변수를 기다리는 모든 프로세서를 깨운다
		  release(&tickslock);
		  upTicks(myproc());
	  }
	  lapiceoi();
	  break;
  case T_IRQ0 + IRQ_IDE:	// 디스크 컨트롤러의 인터럽트인 경우
    ideintr();
    lapiceoi();
    break;
  case T_IRQ0 + IRQ_IDE+1:
    // Bochs generates spurious IDE1 interrupts.
    break;
  case T_IRQ0 + IRQ_KBD:	// 키보드 인터럽트인 경우
    kbdintr();
    lapiceoi();
    break;
  case T_IRQ0 + IRQ_COM1:	// 무시
    uartintr();
    lapiceoi();
    break;
  case T_IRQ0 + 7:
  case T_IRQ0 + IRQ_SPURIOUS:	// 프로그래밍 오류 인터럽트 처리
    cprintf("cpu%d: spurious interrupt at %x:%x\n",
            cpuid(), tf->cs, tf->eip);
    lapiceoi();
    break;

  //PAGEBREAK: 13
  default:
    if(myproc() == 0 || (tf->cs&3) == 0){
      // In kernel, it must be our mistake.
      cprintf("unexpected trap %d from cpu %d eip %x (cr2=0x%x)\n",
              tf->trapno, cpuid(), tf->eip, rcr2());
      panic("trap");
    }
    // In user space, assume process misbehaved.
    cprintf("pid %d %s: trap %d err %d on cpu %d "
            "eip 0x%x addr 0x%x--kill proc\n",
            myproc()->pid, myproc()->name, tf->trapno,
            tf->err, cpuid(), tf->eip, rcr2());
    myproc()->killed = 1;
  }

  // Force process exit if it has been killed and is in user space.
  // (If it is still executing in the kernel, let it keep running
  // until it gets to the regular system call return.)
  if(myproc() && myproc()->killed && (tf->cs&3) == DPL_USER)
    exit();

  // Force process to give up CPU on clock tick.
  // If interrupts were on while locks held, would need to check nlock.
  // 현재 프로세스에 타이머 인터럽트가 발생한 경우, CPU를 양보한다.
  if(myproc() && myproc()->state == RUNNING &&
     tf->trapno == T_IRQ0+IRQ_TIMER)
    yield();

  // Check if the process has been killed since we yielded
  if(myproc() && myproc()->killed && (tf->cs&3) == DPL_USER)
    exit();
}
