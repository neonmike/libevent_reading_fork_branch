/*
 * Copyright (c) 2008-2012 Niels Provos and Nick Mathewson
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
#ifndef BUFFEREVENT_INTERNAL_H_INCLUDED_
#define BUFFEREVENT_INTERNAL_H_INCLUDED_

#ifdef __cplusplus
extern "C" {
#endif

#include "event2/event-config.h"
#include "event2/event_struct.h"
#include "evconfig-private.h"
#include "event2/util.h"
#include "defer-internal.h"
#include "evthread-internal.h"
#include "event2/thread.h"
#include "ratelim-internal.h"
#include "event2/bufferevent_struct.h"

#include "ipv6-internal.h"
#ifdef _WIN32
#include <ws2tcpip.h>
#endif
#ifdef EVENT__HAVE_NETINET_IN_H
#include <netinet/in.h>
#endif
#ifdef EVENT__HAVE_NETINET_IN6_H
#include <netinet/in6.h>
#endif
/* 这些标志用于表示我们可能拒绝启用 bufferevent 的读或写操作的原因 */

/* 对所有 bufferevent：
	 - 读：当已经读取的数据达到了水位线（watermark）值时使用。
   对过滤型 bufferevent：
	 - 写：当底层 bufferevent 的写缓冲区已填充到其水位线时使用。 */
#define BEV_SUSPEND_WM 0x01

/* 对基础 bufferevent：
	 - 当令牌桶（bandwidth bucket）已耗尽时，暂停操作 */
#define BEV_SUSPEND_BW 0x02

/* 对基础 bufferevent：
	 - 当所属组的令牌桶已耗尽时，暂停操作 */
#define BEV_SUSPEND_BW_GROUP 0x04

/* 对 socket bufferevent：
	 - 当正在等待 DNS 名称解析完成时，不能进行任何操作 */
#define BEV_SUSPEND_LOOKUP 0x08

/* 对基础 bufferevent：
	 - 读操作：当过滤器阻塞了底层 bufferevent（停止读取时） */
#define BEV_SUSPEND_FILT_READ 0x10

/* 定义一个 16 位无符号整型，用于存储暂停标志位 */
typedef ev_uint16_t bufferevent_suspend_flags;

/* bufferevent 限速组结构体 */
struct bufferevent_rate_limit_group {
	/** 组内所有成员列表 */
	LIST_HEAD(rlim_group_member_list, bufferevent_private) members;

	/** 组的当前限速信息 */
	struct ev_token_bucket rate_limit;
	struct ev_token_bucket_cfg rate_limit_cfg;

	/** 若为真，则在令牌桶补充前，不希望从任何成员读取数据 */
	unsigned read_suspended : 1;
	/** 若为真，则在令牌桶补充前，不希望向任何成员写入数据 */
	unsigned write_suspended : 1;
	/** 若为真，上次尝试暂停某个成员的读操作失败，需要重试 */
	unsigned pending_unsuspend_read : 1;
	/** 若为真，上次尝试暂停某个成员的写操作失败，需要重试 */
	unsigned pending_unsuspend_write : 1;

	/*@{*/
	/** 自上次重置以来，该组总共读取或写入的字节数 */
	ev_uint64_t total_read;
	ev_uint64_t total_written;
	/*@}*/

	/** 组内 bufferevent 成员数量 */
	int n_members;

	/** 组内任意成员一次最少允许读或写的字节数 */
	ev_ssize_t min_share;
	ev_ssize_t configured_min_share;

	/** 超时事件：每个 tick 触发一次，用于令牌桶补充 */
	struct event master_refill_event;

	/** 弱随机数生成器的种子，由 lock 保护 */
	struct evutil_weakrand_state weakrand_seed;

	/** 锁，用于保护组内成员。
		注意：此锁应嵌套在每个 bufferevent 锁之内，
		如果持有此锁，不应假设可以锁定其他 bufferevent。 */
	void *lock;
};

/** 单个 bufferevent 的限速字段 */
struct bufferevent_rate_limit {
	/* 链表元素，用于将该 bufferevent_private 存入组中
	   注意：此字段应由组锁保护 */
	LIST_ENTRY(bufferevent_private) next_in_group;

	/** 该 bufferevent 所属的限速组，如果只限速自身则为 NULL */
	struct bufferevent_rate_limit_group *group;

	/** 该 bufferevent 当前的限速状态 */
	struct ev_token_bucket limit;

	/** 指向该 bufferevent 限速配置，可共享使用
		XXX 是否需要引用计数？ */
	struct ev_token_bucket_cfg *cfg;

	/** 超时事件：当该 bufferevent 的令牌桶为空时触发 */
	struct event refill_bucket_event;
};

/**
  bufferevent 结构中所有类型共享但未在 bufferevent_struct.h 中公开的部分。
**/
struct bufferevent_private {
	/** 底层的 bufferevent 主结构体。 */
	struct bufferevent bev;

	/** evbuffer 回调，用于在输入缓冲区上强制执行水位线控制。 */
	struct evbuffer_cb_entry *read_watermarks_cb;

	/** 若置位，则在释放 bufferevent 时需要同时释放锁。 */
	unsigned own_lock : 1;

	/** 标志：若启用了延迟回调（deferred callbacks），且读回调待执行。 */
	unsigned readcb_pending : 1;
	/** 标志：若启用了延迟回调，且写回调待执行。 */
	unsigned writecb_pending : 1;
	/** 标志：当前正在执行连接操作（connecting）。 */
	unsigned connecting : 1;
	/** 标志：连接过早失败（connection refused），
		这是为绕过 bufferevent 抽象层的一个特殊处理。 */
	unsigned connection_refused : 1;

	/** 若启用延迟回调且事件回调待执行，
		此字段记录当前待处理的事件标志。 */
	short eventcb_pending;

	/** 若置位，表示读操作被挂起，直到特定条件解除。
		实际值为条件的位掩码，参见 BEV_SUSPEND_* 标志。 */
	bufferevent_suspend_flags read_suspended;

	/** 若置位，表示写操作被挂起，直到特定条件解除。
		实际值为条件的位掩码，参见 BEV_SUSPEND_* 标志。 */
	bufferevent_suspend_flags write_suspended;

	/** 若启用延迟回调且事件回调待执行，
		此字段保存当前的 socket 错误码（errno）。 */
	int errno_pending;

	/** `bufferevent_socket_connect_hostname` 调用中的 DNS 错误码。 */
	int dns_error;

	/** 用于实现延迟回调的内部结构。 */
	struct event_callback deferred;

	/** 创建该 bufferevent 时所使用的配置选项。 */
	enum bufferevent_options options;

	/** 当前 bufferevent 的引用计数。 */
	int refcnt;

	/** bufferevent 的锁结构，供输入输出缓冲区共享。
		若为 NULL，则表示未启用线程锁。 */
	void *lock;

	/** 不论令牌桶（bucket）允许多大，
		单次读操作的最大读取字节数上限。 */
	ev_ssize_t max_single_read;

	/** 不论令牌桶允许多大，
		单次写操作的最大写入字节数上限。 */
	ev_ssize_t max_single_write;

	/** 与该 bufferevent 关联的限速控制信息。 */
	struct bufferevent_rate_limit *rate_limiting;

	/** 保存连接地址，用于提取 IP 地址。
		某些服务器在客户端关闭前主动重置连接，
		此时无法在 close 回调中提取 IP，
		因此需在连接成功或解析完成后保存，
		以避免重试时的额外 DNS 请求（UDP 解析较慢）。 */
	union {
		struct sockaddr_in6 in6; /** IPv6 地址 */
		struct sockaddr_in in;	 /** IPv4 地址 */
	} conn_address;

	/** 正在进行的 DNS 异步解析请求对象。 */
	struct evdns_getaddrinfo_request *dns_request;
};


/** Possible operations for a control callback. */
enum bufferevent_ctrl_op {
	BEV_CTRL_SET_FD,
	BEV_CTRL_GET_FD,
	BEV_CTRL_GET_UNDERLYING,
	BEV_CTRL_CANCEL_ALL
};

/** Possible data types for a control callback */
union bufferevent_ctrl_data {
	void *ptr;
	evutil_socket_t fd;
};

/**
   Implementation table for a bufferevent: holds function pointers and other
   information to make the various bufferevent types work.
*/
struct bufferevent_ops {
	/** The name of the bufferevent's type. */
	const char *type;
	/** At what offset into the implementation type will we find a
		bufferevent structure?

		Example: if the type is implemented as
		struct bufferevent_x {
		   int extra_data;
		   struct bufferevent bev;
		}
		then mem_offset should be offsetof(struct bufferevent_x, bev)
	*/
	off_t mem_offset;

	/** Enables one or more of EV_READ|EV_WRITE on a bufferevent.  Does
		not need to adjust the 'enabled' field.  Returns 0 on success, -1
		on failure.
	 */
	int (*enable)(struct bufferevent *, short);

	/** Disables one or more of EV_READ|EV_WRITE on a bufferevent.  Does
		not need to adjust the 'enabled' field.  Returns 0 on success, -1
		on failure.
	 */
	int (*disable)(struct bufferevent *, short);

	/** Detatches the bufferevent from related data structures. Called as
	 * soon as its reference count reaches 0. */
	void (*unlink)(struct bufferevent *);

	/** Free any storage and deallocate any extra data or structures used
		in this implementation. Called when the bufferevent is
		finalized.
	 */
	void (*destruct)(struct bufferevent *);

	/** Called when the timeouts on the bufferevent have changed.*/
	int (*adj_timeouts)(struct bufferevent *);

	/** Called to flush data. */
	int (*flush)(struct bufferevent *, short, enum bufferevent_flush_mode);

	/** Called to access miscellaneous fields. */
	int (*ctrl)(struct bufferevent *, enum bufferevent_ctrl_op,
		union bufferevent_ctrl_data *);
};

extern const struct bufferevent_ops bufferevent_ops_socket;
extern const struct bufferevent_ops bufferevent_ops_filter;
extern const struct bufferevent_ops bufferevent_ops_pair;

#define BEV_IS_SOCKET(bevp) ((bevp)->be_ops == &bufferevent_ops_socket)
#define BEV_IS_FILTER(bevp) ((bevp)->be_ops == &bufferevent_ops_filter)
#define BEV_IS_PAIR(bevp) ((bevp)->be_ops == &bufferevent_ops_pair)

#if defined(EVENT__HAVE_OPENSSL)
extern const struct bufferevent_ops bufferevent_ops_openssl;
#define BEV_IS_OPENSSL(bevp) ((bevp)->be_ops == &bufferevent_ops_openssl)
#else
#define BEV_IS_OPENSSL(bevp) 0
#endif

#ifdef _WIN32
extern const struct bufferevent_ops bufferevent_ops_async;
#define BEV_IS_ASYNC(bevp) ((bevp)->be_ops == &bufferevent_ops_async)
#else
#define BEV_IS_ASYNC(bevp) 0
#endif

/** Initialize the shared parts of a bufferevent. */
EVENT2_EXPORT_SYMBOL
int bufferevent_init_common_(struct bufferevent_private *, struct event_base *,
	const struct bufferevent_ops *, enum bufferevent_options options);

/** For internal use: temporarily stop all reads on bufev, until the conditions
 * in 'what' are over. */
/** 内部使用：暂时停止 bufferevent 的所有读操作，
 * 直到 'what' 指定的条件解除。
 */
EVENT2_EXPORT_SYMBOL
void bufferevent_suspend_read_(
	struct bufferevent *bufev, bufferevent_suspend_flags what);
/** For internal use: clear the conditions 'what' on bufev, and re-enable
 * reading if there are no conditions left. */
EVENT2_EXPORT_SYMBOL
void bufferevent_unsuspend_read_(
	struct bufferevent *bufev, bufferevent_suspend_flags what);

/** For internal use: temporarily stop all writes on bufev, until the conditions
 * in 'what' are over. */
void bufferevent_suspend_write_(
	struct bufferevent *bufev, bufferevent_suspend_flags what);
/** For internal use: clear the conditions 'what' on bufev, and re-enable
 * writing if there are no conditions left. */
void bufferevent_unsuspend_write_(
	struct bufferevent *bufev, bufferevent_suspend_flags what);

#define bufferevent_wm_suspend_read(b) \
	bufferevent_suspend_read_((b), BEV_SUSPEND_WM)
#define bufferevent_wm_unsuspend_read(b) \
	bufferevent_unsuspend_read_((b), BEV_SUSPEND_WM)

/*
  Disable a bufferevent.  Equivalent to bufferevent_disable(), but
  first resets 'connecting' flag to force EV_WRITE down for sure.

  XXXX this method will go away in the future; try not to add new users.
	See comment in evhttp_connection_reset_() for discussion.

  @param bufev the bufferevent to be disabled
  @param event any combination of EV_READ | EV_WRITE.
  @return 0 if successful, or -1 if an error occurred
  @see bufferevent_disable()
 */
EVENT2_EXPORT_SYMBOL
int bufferevent_disable_hard_(struct bufferevent *bufev, short event);

/** Internal: Set up locking on a bufferevent.  If lock is set, use it.
 * Otherwise, use a new lock. */
EVENT2_EXPORT_SYMBOL
int bufferevent_enable_locking_(struct bufferevent *bufev, void *lock);
/** Internal: backwards compat macro for the now public function
 * Increment the reference count on bufev. */
#define bufferevent_incref_(bufev) bufferevent_incref(bufev)
/** Internal: Lock bufev and increase its reference count.
 * unlocking it otherwise. */
EVENT2_EXPORT_SYMBOL
void bufferevent_incref_and_lock_(struct bufferevent *bufev);
/** Internal: backwards compat macro for the now public function
 * Decrement the reference count on bufev.  Returns 1 if it freed
 * the bufferevent.*/
#define bufferevent_decref_(bufev) bufferevent_decref(bufev)

/** Internal: Drop the reference count on bufev, freeing as necessary, and
 * unlocking it otherwise.  Returns 1 if it freed the bufferevent. */
EVENT2_EXPORT_SYMBOL
int bufferevent_decref_and_unlock_(struct bufferevent *bufev);

/** Internal: If callbacks are deferred and we have a read callback, schedule
 * a readcb.  Otherwise just run the readcb. Ignores watermarks. */
EVENT2_EXPORT_SYMBOL
void bufferevent_run_readcb_(struct bufferevent *bufev, int options);
/** Internal: If callbacks are deferred and we have a write callback, schedule
 * a writecb.  Otherwise just run the writecb. Ignores watermarks. */
EVENT2_EXPORT_SYMBOL
void bufferevent_run_writecb_(struct bufferevent *bufev, int options);
/** Internal: If callbacks are deferred and we have an eventcb, schedule
 * it to run with events "what".  Otherwise just run the eventcb.
 * See bufferevent_trigger_event for meaning of "options". */
EVENT2_EXPORT_SYMBOL
void bufferevent_run_eventcb_(
	struct bufferevent *bufev, short what, int options);

/** Internal: Run or schedule (if deferred or options contain
 * BEV_TRIG_DEFER_CALLBACKS) I/O callbacks specified in iotype.
 * Must already hold the bufev lock. Honors watermarks unless
 * BEV_TRIG_IGNORE_WATERMARKS is in options. */
static inline void bufferevent_trigger_nolock_(
	struct bufferevent *bufev, short iotype, int options);

/* Making this inline since all of the common-case calls to this function in
 * libevent use constant arguments. */
static inline void
bufferevent_trigger_nolock_(
	struct bufferevent *bufev, short iotype, int options)
{
	if ((iotype & EV_READ) &&
		((options & BEV_TRIG_IGNORE_WATERMARKS) ||
			evbuffer_get_length(bufev->input) >= bufev->wm_read.low))
		bufferevent_run_readcb_(bufev, options);
	if ((iotype & EV_WRITE) &&
		((options & BEV_TRIG_IGNORE_WATERMARKS) ||
			evbuffer_get_length(bufev->output) <= bufev->wm_write.low))
		bufferevent_run_writecb_(bufev, options);
}

/** Internal: Add the event 'ev' with timeout tv, unless tv is set to 0, in
 * which case add ev with no timeout. */
EVENT2_EXPORT_SYMBOL
int bufferevent_add_event_(struct event *ev, const struct timeval *tv);

/* =========
 * These next functions implement timeouts for bufferevents that aren't doing
 * anything else with ev_read and ev_write, to handle timeouts.
 * ========= */
/** Internal use: Set up the ev_read and ev_write callbacks so that
 * the other "generic_timeout" functions will work on it.  Call this from
 * the constructor function. */
EVENT2_EXPORT_SYMBOL
void bufferevent_init_generic_timeout_cbs_(struct bufferevent *bev);
/** Internal use: Add or delete the generic timeout events as appropriate.
 * (If an event is enabled and a timeout is set, we add the event.  Otherwise
 * we delete it.)  Call this from anything that changes the timeout values,
 * that enabled EV_READ or EV_WRITE, or that disables EV_READ or EV_WRITE. */
EVENT2_EXPORT_SYMBOL
int bufferevent_generic_adj_timeouts_(struct bufferevent *bev);
EVENT2_EXPORT_SYMBOL
int bufferevent_generic_adj_existing_timeouts_(struct bufferevent *bev);

EVENT2_EXPORT_SYMBOL
enum bufferevent_options bufferevent_get_options_(struct bufferevent *bev);

EVENT2_EXPORT_SYMBOL
const struct sockaddr *bufferevent_socket_get_conn_address_(
	struct bufferevent *bev);

EVENT2_EXPORT_SYMBOL
void bufferevent_socket_set_conn_address_fd_(
	struct bufferevent *bev, evutil_socket_t fd);

EVENT2_EXPORT_SYMBOL
void bufferevent_socket_set_conn_address_(
	struct bufferevent *bev, struct sockaddr *addr, size_t addrlen);


/** Internal use: We have just successfully read data into an inbuf, so
 * reset the read timeout (if any). */
#define BEV_RESET_GENERIC_READ_TIMEOUT(bev)                   \
	do {                                                      \
		if (evutil_timerisset(&(bev)->timeout_read))          \
			event_add(&(bev)->ev_read, &(bev)->timeout_read); \
	} while (0)
/** Internal use: We have just successfully written data from an inbuf, so
 * reset the read timeout (if any). */
#define BEV_RESET_GENERIC_WRITE_TIMEOUT(bev)                    \
	do {                                                        \
		if (evutil_timerisset(&(bev)->timeout_write))           \
			event_add(&(bev)->ev_write, &(bev)->timeout_write); \
	} while (0)
#define BEV_DEL_GENERIC_READ_TIMEOUT(bev) event_del(&(bev)->ev_read)
#define BEV_DEL_GENERIC_WRITE_TIMEOUT(bev) event_del(&(bev)->ev_write)


/** Internal: Given a bufferevent, return its corresponding
 * bufferevent_private. */
#define BEV_UPCAST(b) EVUTIL_UPCAST((b), struct bufferevent_private, bev)

#ifdef EVENT__DISABLE_THREAD_SUPPORT
#define BEV_LOCK(b) EVUTIL_NIL_STMT_
#define BEV_UNLOCK(b) EVUTIL_NIL_STMT_
#else
/** Internal: Grab the lock (if any) on a bufferevent */
#define BEV_LOCK(b)                                          \
	do {                                                     \
		struct bufferevent_private *locking = BEV_UPCAST(b); \
		EVLOCK_LOCK(locking->lock, 0);                       \
	} while (0)

/** Internal: Release the lock (if any) on a bufferevent */
#define BEV_UNLOCK(b)                                        \
	do {                                                     \
		struct bufferevent_private *locking = BEV_UPCAST(b); \
		EVLOCK_UNLOCK(locking->lock, 0);                     \
	} while (0)
#endif


/* ==== For rate-limiting. */

EVENT2_EXPORT_SYMBOL
int bufferevent_decrement_write_buckets_(
	struct bufferevent_private *bev, ev_ssize_t bytes);
EVENT2_EXPORT_SYMBOL
int bufferevent_decrement_read_buckets_(
	struct bufferevent_private *bev, ev_ssize_t bytes);
EVENT2_EXPORT_SYMBOL
ev_ssize_t bufferevent_get_read_max_(struct bufferevent_private *bev);
EVENT2_EXPORT_SYMBOL
ev_ssize_t bufferevent_get_write_max_(struct bufferevent_private *bev);

int bufferevent_ratelim_init_(struct bufferevent_private *bev);

#ifdef __cplusplus
}
#endif


#endif /* BUFFEREVENT_INTERNAL_H_INCLUDED_ */
