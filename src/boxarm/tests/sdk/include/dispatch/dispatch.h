#pragma once
#include <_boxarm_sdk.h>
#include <stdint.h>
#include <time.h>
__BOXARM_BEGIN
typedef struct dispatch_object_s *dispatch_object_t;
typedef struct dispatch_queue_s *dispatch_queue_t;
typedef struct dispatch_queue_attr_s *dispatch_queue_attr_t;
typedef struct dispatch_group_s *dispatch_group_t;
typedef struct dispatch_semaphore_s *dispatch_semaphore_t;
typedef struct dispatch_source_s *dispatch_source_t;
typedef const struct dispatch_source_type_s *dispatch_source_type_t;
typedef uint64_t dispatch_time_t;
typedef long dispatch_once_t;
typedef void (^dispatch_block_t)(void);
typedef void (*dispatch_function_t)(void *);

#define DISPATCH_TIME_NOW (0ull)
#define DISPATCH_TIME_FOREVER (~0ull)
#define DISPATCH_WALLTIME_NOW (~1ull)
#define NSEC_PER_SEC 1000000000ull
#define NSEC_PER_MSEC 1000000ull
#define USEC_PER_SEC 1000000ull
#define NSEC_PER_USEC 1000ull

#define DISPATCH_QUEUE_PRIORITY_HIGH 2
#define DISPATCH_QUEUE_PRIORITY_DEFAULT 0
#define DISPATCH_QUEUE_PRIORITY_LOW (-2)
#define DISPATCH_QUEUE_PRIORITY_BACKGROUND (-32768)
#define QOS_CLASS_USER_INITIATED 0x19
#define QOS_CLASS_DEFAULT 0x15
#define QOS_CLASS_UTILITY 0x11

extern struct dispatch_queue_s _dispatch_main_q;
extern struct dispatch_queue_attr_s _dispatch_queue_attr_concurrent;
#define dispatch_get_main_queue() (&_dispatch_main_q)
#define DISPATCH_QUEUE_SERIAL ((dispatch_queue_attr_t)0)
#define DISPATCH_QUEUE_CONCURRENT (&_dispatch_queue_attr_concurrent)
#define DISPATCH_APPLY_AUTO ((dispatch_queue_t)0)
#define DISPATCH_CURRENT_QUEUE_LABEL ((dispatch_queue_t)0)

extern const struct dispatch_source_type_s _dispatch_source_type_data_add, _dispatch_source_type_data_or,
    _dispatch_source_type_data_replace, _dispatch_source_type_read, _dispatch_source_type_write,
    _dispatch_source_type_signal, _dispatch_source_type_timer, _dispatch_source_type_proc;
#define DISPATCH_SOURCE_TYPE_DATA_ADD (&_dispatch_source_type_data_add)
#define DISPATCH_SOURCE_TYPE_DATA_OR (&_dispatch_source_type_data_or)
#define DISPATCH_SOURCE_TYPE_DATA_REPLACE (&_dispatch_source_type_data_replace)
#define DISPATCH_SOURCE_TYPE_READ (&_dispatch_source_type_read)
#define DISPATCH_SOURCE_TYPE_WRITE (&_dispatch_source_type_write)
#define DISPATCH_SOURCE_TYPE_SIGNAL (&_dispatch_source_type_signal)
#define DISPATCH_SOURCE_TYPE_TIMER (&_dispatch_source_type_timer)
#define DISPATCH_SOURCE_TYPE_PROC (&_dispatch_source_type_proc)
#define DISPATCH_PROC_EXIT 0x80000000ul

void dispatch_retain(void *);
void dispatch_release(void *);
void *dispatch_get_context(void *);
void dispatch_set_context(void *, void *);
void dispatch_set_finalizer_f(void *, dispatch_function_t);
void dispatch_suspend(void *);
void dispatch_resume(void *);
void dispatch_activate(void *);
void dispatch_set_target_queue(void *, dispatch_queue_t);

dispatch_queue_t dispatch_queue_create(const char *, dispatch_queue_attr_t);
dispatch_queue_t dispatch_queue_create_with_target(const char *, dispatch_queue_attr_t, dispatch_queue_t)
    __asm("_dispatch_queue_create_with_target$V2");
dispatch_queue_attr_t dispatch_queue_attr_make_initially_inactive(dispatch_queue_attr_t);
dispatch_queue_attr_t dispatch_queue_attr_make_with_qos_class(dispatch_queue_attr_t, int, int);
dispatch_queue_t dispatch_get_global_queue(intptr_t, uintptr_t);
const char *dispatch_queue_get_label(dispatch_queue_t);
void dispatch_queue_set_specific(dispatch_queue_t, const void *, void *, dispatch_function_t);
void *dispatch_queue_get_specific(dispatch_queue_t, const void *);
void *dispatch_get_specific(const void *);
void dispatch_assert_queue(dispatch_queue_t) __asm("_dispatch_assert_queue$V2");
void dispatch_assert_queue_not(dispatch_queue_t) __asm("_dispatch_assert_queue_not$V2");

void dispatch_async(dispatch_queue_t, dispatch_block_t);
void dispatch_async_f(dispatch_queue_t, void *, dispatch_function_t);
void dispatch_sync(dispatch_queue_t, dispatch_block_t);
void dispatch_sync_f(dispatch_queue_t, void *, dispatch_function_t);
void dispatch_barrier_async(dispatch_queue_t, dispatch_block_t);
void dispatch_barrier_sync(dispatch_queue_t, dispatch_block_t);
void dispatch_after(dispatch_time_t, dispatch_queue_t, dispatch_block_t);
void dispatch_after_f(dispatch_time_t, dispatch_queue_t, void *, dispatch_function_t);
void dispatch_apply(size_t, dispatch_queue_t, void (^)(size_t));
void dispatch_apply_f(size_t, dispatch_queue_t, void *, void (*)(void *, size_t));
void dispatch_once(dispatch_once_t *, dispatch_block_t);
void dispatch_once_f(dispatch_once_t *, void *, dispatch_function_t);
void dispatch_main(void) __attribute__((noreturn));

dispatch_group_t dispatch_group_create(void);
void dispatch_group_enter(dispatch_group_t);
void dispatch_group_leave(dispatch_group_t);
intptr_t dispatch_group_wait(dispatch_group_t, dispatch_time_t);
void dispatch_group_async(dispatch_group_t, dispatch_queue_t, dispatch_block_t);
void dispatch_group_async_f(dispatch_group_t, dispatch_queue_t, void *, dispatch_function_t);
void dispatch_group_notify(dispatch_group_t, dispatch_queue_t, dispatch_block_t);

dispatch_semaphore_t dispatch_semaphore_create(intptr_t);
intptr_t dispatch_semaphore_wait(dispatch_semaphore_t, dispatch_time_t);
intptr_t dispatch_semaphore_signal(dispatch_semaphore_t);

dispatch_time_t dispatch_time(dispatch_time_t, int64_t);
dispatch_time_t dispatch_walltime(const struct timespec *, int64_t);

dispatch_source_t dispatch_source_create(dispatch_source_type_t, uintptr_t, uintptr_t, dispatch_queue_t);
void dispatch_source_set_event_handler(dispatch_source_t, dispatch_block_t);
void dispatch_source_set_event_handler_f(dispatch_source_t, dispatch_function_t);
void dispatch_source_set_cancel_handler(dispatch_source_t, dispatch_block_t);
void dispatch_source_set_registration_handler(dispatch_source_t, dispatch_block_t);
void dispatch_source_cancel(dispatch_source_t);
intptr_t dispatch_source_testcancel(dispatch_source_t);
uintptr_t dispatch_source_get_handle(dispatch_source_t);
uintptr_t dispatch_source_get_data(dispatch_source_t);
void dispatch_source_merge_data(dispatch_source_t, uintptr_t);
void dispatch_source_set_timer(dispatch_source_t, dispatch_time_t, uint64_t, uint64_t);
__BOXARM_END
