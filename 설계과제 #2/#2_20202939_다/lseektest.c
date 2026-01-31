#include "types.h"
#include "stat.h"
#include "user.h"
#include "fcntl.h"

void printFileContent(int fd, int mode);

int main(int argc, char *argv[]) {
	int fd;
	int offset;
	
	// 사용자 인자가 제대로 들어왔는지 검사
	if(argc < 4) {
		printf(1, "usage : lseektest <filename> <offset> <string>\n");
		exit();
	}
	
	// 파일 오픈
	fd = open(argv[1], O_RDWR);
	if(fd < 0) {
		printf(1, "file open error\n");
		exit();
	}

	// 기존 파일의 내용 출력
	printFileContent(fd, 0);

	// 파일 offset 변경
	if((offset = lseek(fd, atoi(argv[2]), 0)) < 0) {
		printf(1, "lseek error\n");
		close(fd);
		exit();
	}
	
	// 파일에 새로운 내용 덮어쓰기
	if(write(fd, argv[3], 5) < 5) {
		printf(1, "write error\n");
		close(fd);
		exit();
	}
	
	// 파일의 맨 뒤면 \n 추가하기
	if(lseek(fd, 0, 1) == lseek(fd, 0, 2)) {
		if(write(fd, "\n", 1) < 1) {
			printf(1, "EOF write error\n");
			close(fd);
			exit();
		}
	}
	
	// 변경된 파일의 내용 출력
	printFileContent(fd, 1);
	
	// 열었던 파일을 닫고 함수 끝내기
	close(fd);
	exit();
}

#define BUF_SIZE 512

// 파일의 내용을 표준출력에 출력하는 함수
void printFileContent(int fd, int mode) {	
	int read_byte;
	char buffer[BUF_SIZE];
	
	// 파일 오프셋을 맨 앞으로 초기화
	lseek(fd, 0, 0);	
	
	// 모드에 따라 이전 파일인지 이후 파일인지 출력
	if(mode == 0) {
		printf(1, "Before : ");
	}
	else if(mode == 1) {
		printf(1, "After : ");
	}
	
	// 파일 내용을 출력
	while((read_byte = read(fd, buffer, BUF_SIZE)) > 0) {
		if(write(1, buffer, read_byte) != read_byte) {
			printf(1, "file write error\n");
			exit();
		}
	}
	
	if(read_byte < 0) {
		printf(1, "file read error\n");
	}
}
