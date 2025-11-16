/*
  This example program provides a trivial server program that listens for TCP
  connections on port 9995.  When they arrive, it writes a short message to
  each client connection, and closes each connection once it is flushed.

  Where possible, it exits cleanly in response to a SIGINT (ctrl-c).
*/
/*
  本示例程序提供了一个简单的服务器程序，监听端口 9995 上的 TCP 连接。
  当有连接到来时，它会向每个客户端连接写入一条简短的消息，并在消息刷新后关闭连接。

  如果可能的话，它会在收到 SIGINT（ctrl-c）信号时干净地退出。
*/

#include <string.h>
#include <errno.h>
#include <stdio.h>
#include <signal.h>
#ifndef _WIN32
#include <netinet/in.h>
#ifdef _XOPEN_SOURCE_EXTENDED
#include <arpa/inet.h>
#endif
#include <sys/socket.h>
#endif

#include <event2/bufferevent.h>
#include <event2/buffer.h>
#include <event2/listener.h>
#include <event2/util.h>
#include <event2/event.h>

static const char MESSAGE[] = "Hello, World!\n";

static const int PORT = 9995;

static void listener_cb(struct evconnlistener *, evutil_socket_t,
	struct sockaddr *, int socklen, void *);
static void conn_writecb(struct bufferevent *, void *);
static void conn_eventcb(struct bufferevent *, short, void *);
static void signal_cb(evutil_socket_t, short, void *);
int
main(int argc, char **argv)
{
	struct event_base *base;		 // 定义事件基底，处理事件循环
	struct evconnlistener *listener; // 定义连接监听器，监听连接请求
	struct event *signal_event;		 // 定义信号事件，用于捕获信号

	struct sockaddr_in sin = {0}; // 定义 IPv4 地址结构，初始化为零

#ifdef _WIN32
	// 如果是 Windows 平台，初始化 Winsock 库
	WSADATA wsa_data;
	WSAStartup(0x0201, &wsa_data); // 启动 Winsock 2.1
#endif

	// 创建一个新的事件基底，处理所有的事件
	base = event_base_new();
	if (!base) {
		fprintf(stderr, "Could not initialize libevent!\n");
		return 1; // 如果创建失败，打印错误并退出
	}

	// 配置监听的 IPv4 地址和端口
	sin.sin_family = AF_INET;	// 地址族设置为 IPv4
	sin.sin_port = htons(PORT); // 端口号设置为 `PORT`，转换为网络字节序

	// 创建并绑定一个连接监听器，用于监听进入的连接请求
	listener = evconnlistener_new_bind(base, listener_cb, (void *)base,
		LEV_OPT_REUSEABLE | LEV_OPT_CLOSE_ON_FREE, -1, (struct sockaddr *)&sin,
		sizeof(sin));

	// 如果监听器创建失败，输出错误信息并退出
	if (!listener) {
		fprintf(stderr, "Could not create a listener!\n");
		return 1;
	}

	// 创建一个新的信号事件，用于捕捉 `SIGINT` 信号（通常是 Ctrl+C）
	signal_event = evsignal_new(base, SIGINT, signal_cb, (void *)base);

	// 如果信号事件创建失败或添加到事件基底失败，输出错误信息并退出
	if (!signal_event || event_add(signal_event, NULL) < 0) {
		fprintf(stderr, "Could not create/add a signal event!\n");
		return 1;
	}

	// 启动事件循环，开始处理事件
	event_base_dispatch(base);

	// 事件循环结束后，清理资源
	evconnlistener_free(listener); // 释放监听器资源
	event_free(signal_event);	   // 释放信号事件资源
	event_base_free(base);		   // 释放事件基底资源

	// 输出完成信息
	printf("done\n");

	return 0; // 程序正常退出
}
// 连接建立完成所谓的回调的处理方式
static void
listener_cb(struct evconnlistener *listener, evutil_socket_t fd,
	struct sockaddr *sa, int socklen, void *user_data)
{
	struct event_base *base = user_data; // 获取事件基底
	struct bufferevent *bev; // 定义一个 bufferevent 用于处理连接的 I/O

	// 创建一个新的 bufferevent，它会关联到传入的套接字 fd。
	// BEV_OPT_CLOSE_ON_FREE：当 bufferevent 被释放时，底层的套接字也会自动关闭
	bev = bufferevent_socket_new(base, fd, BEV_OPT_CLOSE_ON_FREE);
	if (!bev) {
		// 如果创建 bufferevent 失败，输出错误信息，并中断事件循环
		fprintf(stderr, "Error constructing bufferevent!");
		event_base_loopbreak(base); // 中断事件循环
		return;
	}

	// 设置 bufferevent 的回调函数
	// 这里只为写回调和事件回调函数设置了具体的处理函数，读回调函数设置为
	// NULL，表示不处理读取事件
	bufferevent_setcb(bev, NULL, conn_writecb, conn_eventcb, NULL);

	// 启用写操作，使得 bufferevent 准备好可以执行写操作
	bufferevent_enable(bev, EV_WRITE);

	// 禁用读操作，意味着此连接不会立即触发读取事件
	bufferevent_disable(bev, EV_READ);

	// 通过 bufferevent 写入消息
	// MESSAGE 是一个预定义的宏或字符串常量，表示要发送的消息
	bufferevent_write(bev, MESSAGE, strlen(MESSAGE));
}

static void
conn_writecb(struct bufferevent *bev, void *user_data)
{
	struct evbuffer *output =
		bufferevent_get_output(bev); // 获取 bufferevent 的输出缓冲区
	if (evbuffer_get_length(output) ==
		0) { // 如果输出缓冲区为空，表示所有数据已成功写入
		printf("flushed answer\n");
		bufferevent_free(bev); // 释放 bufferevent 资源，关闭与客户端的连接
	}
}
static void
conn_eventcb(struct bufferevent *bev, short events, void *user_data)
{
	if (events & BEV_EVENT_EOF) { // 连接关闭事件
		printf("Connection closed.\n");
	} else if (events & BEV_EVENT_ERROR) { // 连接错误事件
		printf("Got an error on the connection: %s\n",
			strerror(errno)); // 打印错误信息，Win32下使用 strerror(errno)
	}

	// 其他事件不需要处理，因为未启用超时
	bufferevent_free(bev); // 释放 bufferevent 资源
}
static void
signal_cb(evutil_socket_t sig, short events, void *user_data)
{
	struct event_base *base = user_data;
	struct timeval delay = { 2, 0 };

	printf("Caught an interrupt signal; exiting cleanly in two seconds.\n");

	event_base_loopexit(base, &delay); // 设置事件基底退出时间，触发退出事件循环
}
