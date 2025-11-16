/*
 * Copyright (c) 2000-2007 Niels Provos <provos@citi.umich.edu>
 * Copyright (c) 2007-2012 Niels Provos and Nick Mathewson
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. The name of the author may not be used to endorse or promote products
 *    derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
#ifndef EVENT2_BUFFEREVENT_STRUCT_H_INCLUDED_
#define EVENT2_BUFFEREVENT_STRUCT_H_INCLUDED_

/** @file event2/bufferevent_struct.h

  Data structures for bufferevents.  Using these structures may hurt forward
  compatibility with later versions of Libevent: be careful!

  @deprecated Use of bufferevent_struct.h is completely deprecated; these
    structures are only exposed for backward compatibility with programs
    written before Libevent 2.0 that used them.
 */

#ifdef __cplusplus
extern "C" {
#endif

#include <event2/event-config.h>
#ifdef EVENT__HAVE_SYS_TYPES_H
#include <sys/types.h>
#endif
#ifdef EVENT__HAVE_SYS_TIME_H
#include <sys/time.h>
#endif

/* For int types. */
#include <event2/util.h>
/* For struct event */
#include <event2/event_struct.h>

struct event_watermark {
	size_t low;
	size_t high;
};
/**
  bufferevent 的共享实现。

  该类型仅因历史原因而公开——旧版本中它是可见的，
  并且有些代码可能依赖于直接操作它。
  否则，不建议依赖此结构体的布局、大小或内容：
  它相当不稳定，并且在未来版本中**一定会变化**。
**/
struct bufferevent {
	/** 创建该 bufferevent 时所属的事件基础对象（event_base）。 */
	struct event_base *ev_base;

	/** 指向函数指针表的指针，用于定义 bufferevent 的具体行为。 */
	const struct bufferevent_ops *be_ops; // 这是典型的行为方向解释

	/** 读事件：当超时发生或套接字可读时触发。
	    仅某些 bufferevent 子类型使用。 */
	struct event ev_read;

	/** 写事件：当超时发生或套接字可写时触发。
	    仅某些 bufferevent 子类型使用。 */
	struct event ev_write;

	/** 输入缓冲区。只有 bufferevent 自身可以往其中写入数据，
	    用户只能读取或清空该缓冲区。 */
	struct evbuffer *input;

	/** 输出缓冲区。只有 bufferevent 自身可以从中读取数据，
	    用户可以向其中写入数据。 */
	struct evbuffer *output;

	/** 读/写水位线，用于控制读写缓冲区的数据量阈值。 */
	struct event_watermark wm_read;
	struct event_watermark wm_write;

	/** 用户定义的读回调函数。 */
	bufferevent_data_cb readcb;
	/** 用户定义的写回调函数。 */
	bufferevent_data_cb writecb;
	/** 错误或事件回调函数（原本应命名为 eventcb，但为兼容旧代码未改名）。 */
	bufferevent_event_cb errorcb;
	/** 回调函数参数指针。 */
	void *cbarg;

	/** 读操作的超时时间。 */
	struct timeval timeout_read;
	/** 写操作的超时时间。 */
	struct timeval timeout_write;

	/** 当前启用的事件集合：目前支持 EV_READ 和 EV_WRITE。 */
	short enabled;
};


#ifdef __cplusplus
}
#endif

#endif /* EVENT2_BUFFEREVENT_STRUCT_H_INCLUDED_ */
