#include "types.h"
#include "stat.h"
#include "user.h"

int main(int argc, char** argv) {
	int pid1, pid2, pid3;
	set_proc_info(3, 0, 0, 0, -1);

	printf(1, "start scheduler_test\n");
	
	pid1 = fork();

	if(pid1 < 0) {
		printf(1, "fork failed\n");
		exit();
	}
	else if(pid1 == 0) {
		pid2 = fork();

		if(pid2 < 0) {
			printf(1, "fork failed\n");
			exit();
		}
		else if(pid2 == 0) {
			pid3 = fork();
			if(pid3 < 0) {
				printf(1, "fork failed\n");
				exit();
			}
			else if(pid3 == 0) {
				set_proc_info(2, 0, 0, 0, 300);
				for(;;){}
			}
			else {
				sleep(1);
				set_proc_info(2, 0, 0, 0, 300);
				for(;;) {}
			}
		}
		else{
			sleep(2);
			set_proc_info(2, 0, 0, 0, 300);
			for(;;) {}
		}
	}
	else {
		wait();
		wait();
		printf(1, "end of scheduler_test\n");
		exit();
	}
}
