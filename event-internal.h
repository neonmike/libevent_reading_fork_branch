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
#ifndef EVENT_INTERNAL_H_INCLUDED_
#define EVENT_INTERNAL_H_INCLUDED_

#ifdef __cplusplus
extern "C" {
#endif

#include "event2/event-config.h"
#include "evconfig-private.h"

#include <time.h>
#include <sys/queue.h>
#include "event2/event_struct.h"
#include "minheap-internal.h"
#include "evsignal-internal.h"
#include "mm-internal.h"
#include "defer-internal.h"

/* map union members back */

/* mutually exclusive */
#define ev_signal_next ev_.ev_signal.ev_signal_next
#define ev_io_next ev_.ev_io.ev_io_next
#define ev_io_timeout ev_.ev_io.ev_timeout

/* used only by signals */
#define ev_ncalls ev_.ev_signal.ev_ncalls
#define ev_pncalls ev_.ev_signal.ev_pncalls

#define ev_pri ev_evcallback.evcb_pri
#define ev_flags ev_evcallback.evcb_flags
#define ev_closure ev_evcallback.evcb_closure
#define ev_callback ev_evcallback.evcb_cb_union.evcb_callback
#define ev_arg ev_evcallback.evcb_arg

/** @name Event closure codes

	Possible values for evcb_closure in struct event_callback

	@{
 */
/** A regular event. Uses the evcb_callback callback */
#define EV_CLOSURE_EVENT 0
/** A signal event. Uses the evcb_callback callback */
#define EV_CLOSURE_EVENT_SIGNAL 1
/** A persistent non-signal event. Uses the evcb_callback callback */
#define EV_CLOSURE_EVENT_PERSIST 2
/** A simple callback. Uses the evcb_selfcb callback. */
#define EV_CLOSURE_CB_SELF 3
/** A finalizing callback. Uses the evcb_cbfinalize callback. */
#define EV_CLOSURE_CB_FINALIZE 4
/** A finalizing event. Uses the evcb_evfinalize callback. */
#define EV_CLOSURE_EVENT_FINALIZE 5
/** A finalizing event that should get freed after. Uses the evcb_evfinalize
 * callback. */
#define EV_CLOSURE_EVENT_FINALIZE_FREE 6



/**
 * 本质上是一个 后端接口表（vtable 风格）
 * 用于支持不同的 IO 多路复用机制（如 epoll、kqueue、select 等）
 */
/** @} */
/** 定义事件后端的结构体，用于指定某个 event_base 的后端。 */
struct eventop {
	/** 该后端的名称 */
	const char *name;

	/**
	 * 用于设置 event_base 使用该后端的函数。
	 * 它应该创建一个新结构体，保存运行该后端所需的所有信息，并返回该结构体的指针。
	 * 返回的指针将被存储在 event_base 的 evbase 字段中。
	 * 如果失败，该函数应返回 NULL。
	 */
	void *(*init)(struct event_base *);

	/**
	 * 启用给定文件描述符（fd）或信号的读取/写入操作。
	 * 参数 'events' 是我们希望启用的事件，可能包括 EV_READ、EV_WRITE、EV_SIGNAL
	 * 和 EV_ET 中的一个或多个。 'old' 是之前在该文件描述符上启用的事件。
	 * 'fdinfo' 是由 evmap 关联的与该文件描述符相关的结构体，它的大小由下面的
	 * fdinfo_len 字段定义。 在第一次添加该文件描述符时，'fdinfo' 将被初始化为
	 * 0。 函数应在成功时返回 0，出错时返回 -1。
	 */
	int (*add)(struct event_base *, evutil_socket_t fd, short old, short events,
		void *fdinfo);

	/**
	 * 与 "add" 函数相似，但 'events' 参数包含的是我们希望禁用的事件。
	 */
	int (*del)(struct event_base *, evutil_socket_t fd, short old, short events,
		void *fdinfo);

	/**
	 * 实现事件循环核心的函数。
	 * 它必须查看哪些已添加的事件已就绪，并通过调用 event_active（通常通过
	 * event_io_active 等）来触发每个活动事件。 如果成功，它应返回 0，出错时返回
	 * -1。
	 */
	int (*dispatch)(struct event_base *, struct timeval *);

	/**
	 * 用于清理并释放与 event_base 相关的数据。
	 */
	void (*dealloc)(struct event_base *);

	/**
	 * 标志：如果我们需要在 fork 后重新初始化 event_base，则设置此标志。
	 */
	int need_reinit;

	/**
	 * 该后端可以提供的事件方法特性的位图。
	 */
	enum event_method_feature features;

	/**
	 * 对于每个具有一个或多个活动事件的文件描述符，我们应该记录的额外信息的长度。
	 * 这些信息会作为 evmap 条目的一部分记录，并作为参数传递给上面的 add 和 del
	 * 函数。
	 */
	size_t fdinfo_len;
};


#ifdef _WIN32
/* If we're on win32, then file descriptors are not nice low densely packed
   integers.  Instead, they are pointer-like windows handles, and we want to
   use a hashtable instead of an array to map fds to events.
*/
#define EVMAP_USE_HT
#endif

/* #define HT_CACHE_HASH_VALS */

#ifdef EVMAP_USE_HT
#define HT_NO_CACHE_HASH_VALUES
#include "ht-internal.h"
struct event_map_entry;
HT_HEAD(event_io_map, event_map_entry);
#else
#define event_io_map event_signal_map
#endif

/* Used to map signal numbers to a list of events.  If EVMAP_USE_HT is not
   defined, this structure is also used as event_io_map, which maps fds to a
   list of events.
*/
struct event_signal_map {
	/* An array of evmap_io * or of evmap_signal *; empty entries are
	 * set to NULL. */
	void **entries;
	/* The number of entries available in entries */
	int nentries;
};

/* A list of events waiting on a given 'common' timeout value.  Ordinarily,
 * events waiting for a timeout wait on a minheap.  Sometimes, however, a
 * queue can be faster.
 **/
struct common_timeout_list {
	/* List of events currently waiting in the queue. */
	struct event_list events;
	/* 'magic' timeval used to indicate the duration of events in this
	 * queue. */
	struct timeval duration;
	/* Event that triggers whenever one of the events in the queue is
	 * ready to activate */
	struct event timeout_event;
	/* The event_base that this timeout list is part of */
	struct event_base *base;
};

/** Mask used to get the real tv_usec value from a common timeout. */
#define COMMON_TIMEOUT_MICROSECONDS_MASK 0x000fffff

struct event_change;

/* List of 'changes' since the last call to eventop.dispatch.  Only maintained
 * if the backend is using changesets. */
struct event_changelist {
	struct event_change *changes;
	int n_changes;
	int changes_size;
};

#ifndef EVENT__DISABLE_DEBUG_MODE
/* Global internal flag: set to one if debug mode is on. */
extern int event_debug_mode_on_;
#define EVENT_DEBUG_MODE_IS_ON() (event_debug_mode_on_)
#else
#define EVENT_DEBUG_MODE_IS_ON() (0)
#endif

TAILQ_HEAD(evcallback_list, event_callback);

/* Sets up an event for processing once */
struct event_once {
	LIST_ENTRY(event_once) next_once;
	struct event ev;

	void (*cb)(evutil_socket_t, short, void *);
	void *arg;
};

struct event_base {
	/** 用于描述这个 event_base 所使用的 backend 的函数指针及其他数据 */
	const struct eventop *
		evsel; // 指向 backend 事件操作的函数指针（例如 poll、epoll、kqueue 等）
	/** 指向 backend 特定数据的指针 */
	void *evbase; // 由 event_base 使用的 backend 特定数据结构

	/** 用于告知 backend 在下次调度时需要处理的变化，仅在 O(1) 后端使用 */
	struct event_changelist
		changelist; // 描述事件添加、删除或修改的变更列表，供 backend 处理

	/** 用于描述该 event_base 所使用的 backend 处理信号的函数指针 */
	const struct eventop *evsigsel; // 信号处理相关的 backend 函数指针
	/** 用于实现通用信号处理代码的数据 */
	struct evsig_info sig; // 处理信号的 backend 特定数据

	/** 当前虚拟事件的数量 */
	int virtual_event_count; // 当前虚拟事件数量
	/** 最大虚拟事件数量 */
	int virtual_event_count_max; // 最大虚拟事件可活动数量
	/** 添加到该 event_base 中的总事件数量 */
	int event_count; // 添加到 event_base 中的事件总数
	/** 最大总事件数量 */
	int event_count_max; // 最大添加的事件总数
	/** 当前活动的事件数量 */
	int event_count_active; // 当前活动的事件数量
	/** 最大活动事件数量 */
	int event_count_active_max; // 最大活动的事件数量

	/** 如果处理完事件后需要终止事件循环，则设置为 1 */
	int event_gotterm; // 事件循环结束标志
	/** 如果需要立即终止事件循环，则设置为 1 */
	int event_break; // 事件循环立即终止标志
	/** 如果需要立即启动新的事件循环，则设置为 1 */
	int event_continue; // 启动新事件循环的标志

	/** 当前正在运行的事件优先级 */
	int event_running_priority; // 当前事件的优先级

	/** 如果正在运行 event_base_loop 函数，则设置为 1，防止递归调用 */
	int running_loop; // 防止事件循环的递归调用

	/** 设置为已“激活”的 deferred_cbs 的数量。这是一个
	 * hack，防止回调饥饿；应该使用 event_config_set_max_dispatch_interval 的
	 * max_callbacks 特性来改进 */
	int n_deferreds_queued; // 当前队列中已激活的 deferred 回调数量

	/* 活动事件管理 */
	/** 一个 nactivequeues 数组，存储活动的
	 * event_callbacks（已触发的，需要调用回调的事件）。低优先级的事件更重要，会阻塞更高优先级的事件。
	 */
	struct evcallback_list
		*activequeues; // 存储活动回调的事件队列（按优先级排序）
	/** activequeues 数组的长度 */
	int nactivequeues; // 活动事件队列的数量
	/** 一个列表，存储下次循环时激活的事件回调，但不在本次循环中激活 */
	struct evcallback_list active_later_queue; // 下次循环时才激活的回调事件列表

	/* 通用超时逻辑 */
	/** 存储所有已知的常见超时值的 common_timeout_list* 数组 */
	struct common_timeout_list **common_timeout_queues; // 常见超时值的队列数组
	/** common_timeout_queues 使用的条目数 */
	int n_common_timeouts; // 使用的超时队列数量
	/** common_timeout_queues 的总大小 */
	int n_common_timeouts_allocated; // 为常见超时队列分配的总空间

	/** 从文件描述符到已启用（已添加）事件的映射 */
	struct event_io_map io; // 文件描述符与事件的映射

	/** 从信号编号到已启用（已添加）事件的映射 */
	struct event_signal_map sigmap; // 信号编号与事件的映射

	/** 带超时的事件的优先队列 */
	struct min_heap timeheap; // 按超时排序的事件优先队列

	/** 存储的 timeval，用于避免过于频繁调用 gettimeofday/clock_gettime */
	struct timeval tv_cache; // 用于缓存时间，减少系统调用

	struct evutil_monotonic_timer
		monotonic_timer; // 单调时间计时器，用于跟踪事件循环的时间

	/** 内部时间（可能来自 clock_gettime）与 gettimeofday 之间的差异 */
	struct timeval
		tv_clock_diff; // 内部时间与外部时间源（如 gettimeofday）的差异
	/** 上次更新 tv_clock_diff 的秒数（单调时间） */
	time_t last_updated_clock_diff; // 上次更新时间差的时间

#ifndef EVENT__DISABLE_THREAD_SUPPORT
	/* 多线程支持 */
	/** 当前运行 event_loop 的线程 ID */
	unsigned long th_owner_id; // 拥有该 event_base 的线程 ID
	/** 防止多个线程同时访问 event_base 的锁 */
	void *th_base_lock; // 用于多线程同步的锁
	/** 在事件处理完成且有等待线程时被通知的条件变量 */
	void *current_event_cond; // 当前事件的等待条件变量
	/** 当前在 current_event_cond 上等待的线程数 */
	int current_event_waiters; // 等待条件变量的线程数
#endif
	/** 当前正在执行其回调的事件 */
	struct event_callback *current_event; // 当前正在处理的事件回调

#ifdef _WIN32
	/** 如果启用了 IOCP 支持，使用此结构 */
	struct event_iocp_port *iocp; // IOCP 支持结构（仅限 Windows）
#endif

	/** 配置 event_base 时使用的标志 */
	enum event_base_config_flag flags; // 配置标志

	struct timeval max_dispatch_time; // 最大调度时间
	int max_dispatch_callbacks;		  // 每次循环中最多处理的回调数
	int limit_callbacks_after_prio;	  // 根据优先级限制回调数

	/* 用于通知主线程唤醒，打破循环等 */
	/** 如果 base 已经有待处理的通知，则为 true，无需再添加 */
	int is_notify_pending; // 是否存在待通知的标志
	/** 一些线程通知函数使用的 socketpair，用于唤醒主线程 */
	evutil_socket_t th_notify_fd[2]; // 用于唤醒主线程的 socket 对
	/** 一些线程通知函数使用的事件，用于唤醒主线程 */
	struct event th_notify; // 用于通知主线程的事件
	/** 用于从其他线程唤醒主线程的函数 */
	int (*th_notify_fn)(struct event_base *base); // 主线程唤醒函数

	/** 用于弱随机数生成器的保存种子。一些 backend 使用此种子确保在 socket
	 * 之间的公平性。由 th_base_lock 保护。 */
	struct evutil_weakrand_state weakrand_seed; // 随机数生成器的状态

	/** 尚未触发的 one-time 事件列表 */
	LIST_HEAD(once_event_list, event_once)
	once_events; // 尚未触发的一次性事件列表
};


struct event_config_entry {
	TAILQ_ENTRY(event_config_entry) next;

	const char *avoid_method;
};

/** Internal structure: describes the configuration we want for an event_base
 * that we're about to allocate. */
struct event_config {
	TAILQ_HEAD(event_configq, event_config_entry)
	entries; // 事件配置条目的队列头

	int n_cpus_hint;							// 提示可用的 CPU 数量
	struct timeval max_dispatch_interval;		// 最大调度时间间隔
	int max_dispatch_callbacks;					// 最大回调次数
	int limit_callbacks_after_prio;				// 限制基于优先级的回调次数
	enum event_method_feature require_features; // 事件方法所需的特性
	enum event_base_config_flag flags;			// 配置标志
};


/* Internal use only: Functions that might be missing from <sys/queue.h> */
#ifndef LIST_END
#define LIST_END(head) NULL
#endif

#ifndef TAILQ_FIRST
#define TAILQ_FIRST(head) ((head)->tqh_first)
#endif
#ifndef TAILQ_END
#define TAILQ_END(head) NULL
#endif
#ifndef TAILQ_NEXT
#define TAILQ_NEXT(elm, field) ((elm)->field.tqe_next)
#endif

#ifndef TAILQ_FOREACH
#define TAILQ_FOREACH(var, head, field)                       \
	for ((var) = TAILQ_FIRST(head); (var) != TAILQ_END(head); \
		(var) = TAILQ_NEXT(var, field))
#endif

#ifndef TAILQ_INSERT_BEFORE
#define TAILQ_INSERT_BEFORE(listelm, elm, field)            \
	do {                                                    \
		(elm)->field.tqe_prev = (listelm)->field.tqe_prev;  \
		(elm)->field.tqe_next = (listelm);                  \
		*(listelm)->field.tqe_prev = (elm);                 \
		(listelm)->field.tqe_prev = &(elm)->field.tqe_next; \
	} while (0)
#endif

#define N_ACTIVE_CALLBACKS(base) ((base)->event_count_active)

int evsig_set_handler_(struct event_base *base, int evsignal, void (*fn)(int));
int evsig_restore_handler_(struct event_base *base, int evsignal);

int event_add_nolock_(
	struct event *ev, const struct timeval *tv, int tv_is_absolute);
/** Argument for event_del_nolock_. Tells event_del not to block on the event
 * if it's running in another thread. */
#define EVENT_DEL_NOBLOCK 0
/** Argument for event_del_nolock_. Tells event_del to block on the event
 * if it's running in another thread, regardless of its value for EV_FINALIZE
 */
#define EVENT_DEL_BLOCK 1
/** Argument for event_del_nolock_. Tells event_del to block on the event
 * if it is running in another thread and it doesn't have EV_FINALIZE set.
 */
#define EVENT_DEL_AUTOBLOCK 2
/** Argument for event_del_nolock_. Tells event_del to proceed even if the
 * event is set up for finalization rather for regular use.*/
#define EVENT_DEL_EVEN_IF_FINALIZING 3
int event_del_nolock_(struct event *ev, int blocking);
int event_remove_timer_nolock_(struct event *ev);

void event_active_nolock_(struct event *ev, int res, short count);
EVENT2_EXPORT_SYMBOL
int event_callback_activate_(struct event_base *, struct event_callback *);
int event_callback_activate_nolock_(
	struct event_base *, struct event_callback *);
int event_callback_cancel_(
	struct event_base *base, struct event_callback *evcb);

void event_callback_finalize_nolock_(struct event_base *base, unsigned flags,
	struct event_callback *evcb, void (*cb)(struct event_callback *, void *));
EVENT2_EXPORT_SYMBOL
void event_callback_finalize_(struct event_base *base, unsigned flags,
	struct event_callback *evcb, void (*cb)(struct event_callback *, void *));
int event_callback_finalize_many_(struct event_base *base, int n_cbs,
	struct event_callback **evcb, void (*cb)(struct event_callback *, void *));


EVENT2_EXPORT_SYMBOL
void event_active_later_(struct event *ev, int res);
void event_active_later_nolock_(struct event *ev, int res);
int event_callback_activate_later_nolock_(
	struct event_base *base, struct event_callback *evcb);
int event_callback_cancel_nolock_(struct event_base *base,
	struct event_callback *evcb, int even_if_finalizing);
void event_callback_init_(struct event_base *base, struct event_callback *cb);

/* FIXME document. */
EVENT2_EXPORT_SYMBOL
void event_base_add_virtual_(struct event_base *base);
void event_base_del_virtual_(struct event_base *base);

/** For debugging: unless assertions are disabled, verify the referential
	integrity of the internal data structures of 'base'.  This operation can
	be expensive.

	Returns on success; aborts on failure.
*/
EVENT2_EXPORT_SYMBOL
void event_base_assert_ok_(struct event_base *base);
void event_base_assert_ok_nolock_(struct event_base *base);


/* Helper function: Call 'fn' exactly once every inserted or active event in
 * the event_base 'base'.
 *
 * If fn returns 0, continue on to the next event. Otherwise, return the same
 * value that fn returned.
 *
 * Requires that 'base' be locked.
 */
int event_base_foreach_event_nolock_(
	struct event_base *base, event_base_foreach_event_cb cb, void *arg);

/* Cleanup function to reset debug mode during shutdown.
 *
 * Calling this function doesn't mean it'll be possible to re-enable
 * debug mode if any events were added.
 */
void event_disable_debug_mode(void);

#ifdef __cplusplus
}
#endif

#endif /* EVENT_INTERNAL_H_INCLUDED_ */
