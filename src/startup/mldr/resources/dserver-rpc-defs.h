#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdio.h>
#include <signal.h>

#include <darlingserver/rpc-supplement.h>
#include <darlingserver/rpc.h>

#include <rtsig.h>

#define dserver_rpc_hooks_msghdr_t struct msghdr
#define dserver_rpc_hooks_iovec_t struct iovec
#define dserver_rpc_hooks_cmsghdr_t struct cmsghdr
#define DSERVER_RPC_HOOKS_CMSG_SPACE CMSG_SPACE
#define DSERVER_RPC_HOOKS_CMSG_FIRSTHDR CMSG_FIRSTHDR
#define DSERVER_RPC_HOOKS_SOL_SOCKET SOL_SOCKET
#define DSERVER_RPC_HOOKS_SCM_RIGHTS SCM_RIGHTS
#define DSERVER_RPC_HOOKS_CMSG_LEN CMSG_LEN
#define DSERVER_RPC_HOOKS_CMSG_DATA CMSG_DATA
#define DSERVER_RPC_HOOKS_ATTRIBUTE static

#define dserver_rpc_hooks_get_pid getpid

#define dserver_rpc_hooks_get_tid() ((pid_t)syscall(SYS_gettid))

#if __x86_64__
	#define dserver_rpc_hooks_get_architecture() dserver_rpc_architecture_x86_64
#elif __i386__
	#define dserver_rpc_hooks_get_architecture() dserver_rpc_architecture_i386
#elif __aarch64__
	#define dserver_rpc_hooks_get_architecture() dserver_rpc_architecture_arm64
#elif __arm__
	#define dserver_rpc_hooks_get_architecture() dserver_rpc_architecture_arm32
#else
	#define dserver_rpc_hooks_get_architecture() dserver_rpc_architecture_invalid
#endif

extern struct sockaddr_un __dserver_socket_address_data;

#define dserver_rpc_hooks_get_server_address() ((void*)&__dserver_socket_address_data)

#define dserver_rpc_hooks_get_server_address_length() sizeof(__dserver_socket_address_data)

#define dserver_rpc_hooks_memcpy memcpy

static long int dserver_rpc_hooks_send_message(int socket, const dserver_rpc_hooks_msghdr_t* message) {
	ssize_t ret = sendmsg(socket, message, 0);
	if (ret < 0) {
		return -errno;
	}
	return ret;
};

#ifdef MLDR_ARM64
extern int mldr_arm64_s2c_reply(const dserver_s2c_call_t* call, size_t size,
                              int fd, const dserver_s2c_replyhdr_t* header, void* reply);
#endif

static long int dserver_rpc_hooks_receive_message(int socket, dserver_rpc_hooks_msghdr_t* out_message) {
	const size_t control_capacity = out_message->msg_controllen;
	for (;;) {
		out_message->msg_controllen = control_capacity;
		ssize_t ret = recvmsg(socket, out_message, 0);
		if (ret < 0)
			return -errno;
		if (ret < sizeof(dserver_s2c_callhdr_t))
			return ret;

		const dserver_s2c_call_t* call = out_message->msg_iov->iov_base;
		if (call->mmap.header.call_number != 0x52cca11)
			return ret;
#ifdef MLDR_ARM64
		dserver_s2c_replyhdr_t header = {
			.call_number = 0x52cca11,
			.pid = dserver_rpc_hooks_get_pid(),
			.tid = dserver_rpc_hooks_get_tid(),
			.architecture = dserver_rpc_hooks_get_architecture(),
			.s2c_number = call->mmap.header.s2c_number,
		};
		int fd = -1;
		struct cmsghdr* control = CMSG_FIRSTHDR(out_message);
		if (control && control->cmsg_level == SOL_SOCKET && control->cmsg_type == SCM_RIGHTS &&
		    control->cmsg_len == CMSG_LEN(sizeof(fd)))
			memcpy(&fd, CMSG_DATA(control), sizeof(fd));

		union {
			dserver_s2c_reply_mmap_t map;
			dserver_s2c_reply_munmap_t unmap;
			dserver_s2c_reply_mprotect_t protect;
			dserver_s2c_reply_msync_t sync;
		} reply;
		int size = mldr_arm64_s2c_reply(call, ret, fd, &header, &reply);
		if (fd >= 0)
			close(fd);
		if (size < 0)
			return size;
		if (sendto(socket, &reply, size, 0, (struct sockaddr*)dserver_rpc_hooks_get_server_address(),
		           dserver_rpc_hooks_get_server_address_length()) < 0)
			return -errno;
#else
		fprintf(stderr, "mldr darlingserver RPC hooks received S2C call\n");
		abort();
#endif
	}
}

#define dserver_rpc_hooks_get_bad_message_status() (-EBADMSG)

#define dserver_rpc_hooks_get_communication_error_status() (-ECOMM)

#define dserver_rpc_hooks_get_broken_pipe_status() (-EPIPE)

#define dserver_rpc_hooks_close_fd close

extern int __dserver_main_thread_socket_fd;
extern _Thread_local int __mldr_worker_rpc_socket_fd;

#define dserver_rpc_hooks_get_socket() (__mldr_worker_rpc_socket_fd >= 0 ? \
	__mldr_worker_rpc_socket_fd : __dserver_main_thread_socket_fd)

#define dserver_rpc_hooks_printf(...) fprintf(stderr, ## __VA_ARGS__)

#define dserver_rpc_hooks_atomic_save_t sigset_t

static void dserver_rpc_hooks_atomic_begin(dserver_rpc_hooks_atomic_save_t* atomic_save) {
	sigset_t set;
	sigfillset(&set);
	sigdelset(&set, LINUX_SIGRTMIN);
	sigdelset(&set, LINUX_SIGRTMIN + 1);
	pthread_sigmask(SIG_BLOCK, &set, atomic_save);
};

static void dserver_rpc_hooks_atomic_end(dserver_rpc_hooks_atomic_save_t* atomic_save) {
	pthread_sigmask(SIG_SETMASK, atomic_save, NULL);
};

#define dserver_rpc_hooks_get_interrupt_status() (-EINTR)

static void dserver_rpc_hooks_push_reply(int socket, const dserver_rpc_hooks_msghdr_t* reply, size_t size) {
	// we shouldn't need to push any replies in mldr
	abort();
};
