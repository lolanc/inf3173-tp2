#include<stdlib.h>
#include<stdio.h>
#include<unistd.h>
#include<string.h>
#include<sys/socket.h>
#include<sys/un.h>

int main(int argc, char* argv[]) {
    if (argc < 2) {
        printf("Usage : client [chemin socket]");
        return 1;
    }

    char* path_service = argv[1];
	int sock = socket(AF_UNIX, SOCK_STREAM, 0);

	struct sockaddr_un addr;
	addr.sun_family = AF_UNIX;
	strncpy(addr.sun_path, path_service, sizeof(addr.sun_path)-1);

	int res = connect(sock, (struct sockaddr*)&addr, sizeof(addr));
	if(res == -1) { perror("connect"); exit(1); }

	write(sock, "abcdef.", 7);

	char buf[9];
	int l = read(sock, buf, 9);
	printf("(%d) = %s\n", l, buf);
	close(sock);
	return 0;
}
