#include "types.h"
#include "stat.h"
#include "user.h"

int main(int argc, char** argv) {
	int pid;
	printf(1, "start scheduler_test\n");
	
	pid = fork();

	if(pid < 0) {
		printf(1, "fork failed\n");
		exit();
	}
	else if(pid == 0) {
		set_proc_info(0,0,0,0,500);
		for(;;){}
	}
	else {
		wait();
		printf(1, "end of scheduler_test\n");
		exit();
	}
}
