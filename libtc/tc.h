/*i*******************************************************/
/*                                                      */
/*  tc.h - shmem task collections                       */
/*                                                      */
/*  created: 6/30/19                                    */
/*                                                      */
/* ******************************************************/

#pragma once

#include <shmem.h>
#include <shmemx.h>

#ifdef __cplusplus
extern "C" {
#endif

#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/time.h>
#include <sys/types.h>

#include <pthread.h>

#include "locality.h"

#ifndef NO_SEATBELTS
#include <assert.h>
#else
#warning "NO_SEATBELTS Defined -- Building without safety check and performance analysis"
#define assert(X)
#endif

// compiler intrinsics for TSC timing, should be okay on clang, gcc, and icc
#include <x86intrin.h>

#include "clod.h"
#include "mutex.h"
#include "termination.h"

#define GTC_MAX_TC              10
#define GTC_MAX_TASK_CLASSES    10
#define GTC_MAX_COUNTERS        10
#define GTC_MAX_COLLECTIONS      2
#define GTC_MAX_CHUNKS       10000
#define GTC_MAX_CLOD_CLOS      100
#define GTC_MAX_FNAMELEN      1024

#define GTC_USE_INTERNAL_TIMERS
#define GTC_USE_TSC_TIMERS


// Enable/Disable different classes of debugging statements by OR-ing these flags
// together to form DEBUGLEVEL
#define DBGINIT    1
#define DBGPROCESS 2
#define DBGGET     4
#define DBGTD      8
#define DBGTASK    16
#define DBGSHRB    32
#define DBGINBOX   64
#define DBGGROUP   128
#define DBGSYNCH   256
#define DBGERR     512
#define DBGWARN   1024
#define DBGMP     2048
#define DBGMEM    4096

#define GTC_DEFAULT_DEBUGLEVEL DBGERR | DBGWARN | DBGINIT // | DBGTD | DBGGET | DBGSHRB | DBGMEM | DBGPROCESS | DBGTASK | DBGSYNCH
#ifndef GTC_DEFAULT_DEBUGLEVEL
 #define GTC_DEFAULT_DEBUGLEVEL  0
#endif

#define UNUSED(expr) do { (void)(expr); } while (0)

#define gtc_lookup(_GTCLKUP) _c->tcs[_GTCLKUP]

#define SCIOTO_DEBUG
// #define SCIOTO_TRACING
#ifdef SCIOTO_DEBUG
  #define gtc_dprintf(...) gtc_dbg_printf(__VA_ARGS__)
  #define gtc_lprintf(lvl, ...) gtc_lvl_dbg_printf(lvl, __VA_ARGS__)
  #define gtc_eprintf(lvl, ...) gtc_lvl_dbg_eprintf(lvl, __VA_ARGS__)

#ifdef SCIOTO_TRACING
  #define GTC_ENTRY(...)  do {\
                             strncpy(_c->curfun, __func__, GTC_MAX_FNAMELEN);\
                             strncpy(_c->curfile, __FILE__, GTC_MAX_FNAMELEN);\
                             _c->curline =  __LINE__;\
                          } while(0)

  #define GTC_EXIT(ret)  do {\
                             strncpy(_c->curfun, "non-saws", GTC_MAX_FNAMELEN);\
                             strncpy(_c->curfile, "non-saws", GTC_MAX_FNAMELEN);\
                             _c->curline = 0;\
                             return ret;\
                         } while(0)

  #define GTC_CHECKPOINT(...) do {\
                                 strncpy(_c->curfile, __FILE__, GTC_MAX_FNAMELEN);\
                                 _c->curline = __LINE__;\
                              } while(0)
#else  // SCIOTO TRACING
  #define GTC_ENTRY(...)
  #define GTC_EXIT(ret)        return ret
  #define GTC_CHECKPOINT(...)
#endif // SCIOTO_TRACING

#else
  #define gtc_dprintf(...) while (0) {};
  #define gtc_lprintf(...) while (0) {};
  #define gtc_eprintf(...) while (0) {};

  #define GTC_ENTRY(...)
  #define GTC_EXIT(ret)        return ret
  #define GTC_CHECKPOINT(...)
#endif

#ifndef offsetof
#define offsetof(type, member)  __builtin_offsetof (type, member)
#endif // offsetof

#define __GTC_MAX_STEAL_SIZE                 500000   // max # of tasks to steal when doing work sp
#define __GTC_RECLAIM_POLLFREQ                    1 // how often do we call ensure()/reclaim()?
//#define __GTC_RECLAIM_POLLFREQ                     20 // use for UTS

// forward refs
struct task_s;
struct saws_shrb_s;
struct sdc_shrb_s;
struct shrb_s;

// basic unit typedefs
typedef int gtc_t;
typedef int task_class_t;
typedef unsigned long tc_counter_t;

// Automatically determine the body size when creating a task pool by scanning
// the list of registered tasks
#define AUTO_BODY_SIZE -1

// TARGET_LOCAL_PROB:  each attempt targets a random node-mate with probability
//                     local_search_factor percent, else a random off-node PE.
// TARGET_LOCAL_SWEEP: visit every node-mate (random start, then in order) before
//                     going off-node; after local_sweep_far off-node attempts, sweep again.
// TARGET_LAWS:        node work bitmap: a random node-mate whose bit is set; if none, a node
//                     whose bitmap (read remotely, far_dir) shows work; else a random off-node PE.
enum target_select_e { TARGET_RANDOM, TARGET_ROUND_ROBIN, TARGET_LOCAL_PROB, TARGET_LOCAL_SWEEP, TARGET_LAWS };
#define GTC_NUM_TARGET_METHODS 5
enum steal_method_e  { STEAL_HALF, STEAL_ALL, STEAL_CHUNK };
enum tc_states { STATE_WORKING = 0, STATE_SEARCHING, STATE_STEALING, STATE_INACTIVE, STATE_TERMINATED };

typedef struct {
  int stealing_enabled;          /* Is stealing enabled?  If not, the load balance is static with pushing */
  int target_selection;          /* One of target_select_e */
  int steal_method;              /* One of steal_method_e  */
  int steals_can_abort;          /* Allow aborting steals  */
  int max_steal_retries;         /* Max number of retries before we abort.  Set low to limit contention. -1 means infinity */
  int max_steal_attempts_local;  /* Max number of lock attempts before we "retry" a local target. */
  int max_steal_attempts_remote; /* Max number of lock attempts before we "retry" a remote target. */
  int chunk_size;                /* Size of a steal when using STEAL_CHUNK */
  int local_search_factor;       /* TARGET_LOCAL_PROB: percent of steal attempts (0-100) aimed at node-mates */
  int local_sweep_far;           /* TARGET_LOCAL_SWEEP: off-node attempts between node sweeps (>= 1) */
  int near_peek;                 /* SAWS: load a node-mate's steal_val before claiming (needs shmem_ptr) */
  int far_dir;                   /* TARGET_LAWS: read remote nodes' bitmaps to pick off-node targets */
  int far_dir_tries;             /* TARGET_LAWS: remote bitmaps read per search step before a blind probe */
  int laws_poll;                 /* TARGET_LAWS: owner checks whether its set bit can be cleared every
                                    laws_poll progress calls (rounded up to a power of two) */
  int laws_near_pct;             /* TARGET_LAWS: percent of search steps (0-100) that consult my node's
                                    bitmap first; the rest go straight to the off-node step (E2c) */
  int laws_eager;                /* TARGET_LAWS: also clear my bit as soon as I run dry (reacquire leaves
                                    nothing public, or get_buf starts a search) (E2c) */
  int laws_rho_pm;               /* two-door queue: export fraction rho in thousandths (1..1000; 1000 = SAWS) */
  int laws_doors;                /* two-door queue, TARGET_LAWS: door policy (laws_doors_e) */
  int laws_refill;               /* two-door queue: near refill on/off */
  int laws_resplit;              /* two-door queue: re-split on/off */
  int laws_near_fresh;           /* two-door queue, TARGET_LAWS: near-bit refresh on/off (adopted by the PI 2026-12-08, off
                                    by default again after e3r): the owner clears its B_near bit at the first progress
                                    call after its near door drains */
} gtc_ldbal_cfg_t;

/* door policies of the two-door queue (design doc Def. door policies) */
enum laws_doors_e { LAWS_DOORS_NEAR_FIRST = 0, LAWS_DOORS_NEAR_ONLY, LAWS_DOORS_ANY,
                    LAWS_DOORS_NEAR_FALLBACK };   /* near-first; after a near miss, the same target's far door */
const char *gtc_laws_doors_name(int doors);
/* doors a claim on the two-door queue may use (tc->laws_door) */
#define LAWS_DOOR_NEAR 1
#define LAWS_DOOR_FAR  2
#define LAWS_DOOR_BOTH 3


/* Contains information about task descriptors
 *
*/
struct task_class_desc_s {
  int body_size;
  void (*cb_execute)(gtc_t gtc, struct task_s *descriptor);
  void *pool; // Allocation pool to avoid alloc cost XXX may want to make this a linked list or do slab allocations
};
typedef struct task_class_desc_s task_class_desc_t;

/* Contains all information about the task
 *
*/
struct task_s{
  // uint32_t      count;      // used by steal-half to determine chunk size
  task_class_t  task_class;
  int           created_by;
  int           priority;
  char          body[0];
};
typedef struct task_s task_t;

/** Target selector state.  Initialize to 0.  */
typedef struct {
  int target_retry;
  int num_retries;
  int last_target;
  int sweep_pos;     // TARGET_LOCAL_SWEEP: current index into the node-mate list
  int sweep_left;    // node-mates left to visit in this sweep
  int far_left;      // off-node attempts left before the next sweep
  uint64_t near_miss; // TARGET_LAWS: node-mates (by node rank) found empty during this search
                      //   (two-door queue: their near doors)
  uint64_t near_miss_far; // two-door queue: node-mates whose far doors were found empty
} gtc_vs_state_t;

/** queue implementation type */
enum gtc_qtype_e {
  GtcQueueSDC,
  GtcQueueSAWS,
  GtcQueueLAWS     // two-door SAWS queue (LAWS M2, laws_shrb.c)
};
typedef enum gtc_qtype_e gtc_qtype_t;

/*
 * internal performance counters and timing structures
 */

/**
 *  timer counter/accumulator (we can use either clock_gettime() or rtsdc() )
 */
#ifdef GTC_USE_TSC_TIMERS
struct tc_timer_s {
  uint64_t total;
  uint64_t last;
  uint64_t temp;
};
typedef struct tc_timer_s tc_timer_t;

#else // GTC_USE_TSC_TIMERS
struct tc_timer_s {
  struct timespec total;  //!< total time accumulated
  struct timespec last;   //!< keeps last start time
  struct timespec temp;   //!< for accumulation
};
typedef struct tc_timer_s tc_timer_t;
#endif // GTC_USE_TSC_TIMERS


// global timers
struct tc_timers_s {
  tc_timer_t process;
  tc_timer_t passive;
  tc_timer_t search;
  tc_timer_t active;
  tc_timer_t steal;
  tc_timer_t put;
  tc_timer_t get;
  tc_timer_t dispersion;
  tc_timer_t imbalance;
  tc_timer_t getbuf;
  tc_timer_t add;
  tc_timer_t addinplace;
  tc_timer_t addfinish;
  tc_timer_t progress;
  tc_timer_t reclaim;
  tc_timer_t ensure;
  tc_timer_t release;
  tc_timer_t reacquire;
  tc_timer_t pushhead;
  tc_timer_t poptail;
  tc_timer_t getsteal;
  tc_timer_t getfail;
  tc_timer_t getsteal_near;  // getsteal/getfail restricted to node-mate targets
  tc_timer_t getfail_near;
  tc_timer_t getmeta;
  tc_timer_t t[5]; // general purpose
};
typedef struct tc_timers_s tc_timers_t;

struct tc_counters_s {
  tc_counter_t         passive_count;             // Number of transitions to passive state
  tc_counter_t         tasks_spawned;             // Number of tasks spawned by this thread
  tc_counter_t         tasks_completed;           // Number of tasks processed by this thread
  tc_counter_t         tasks_stolen;              // Number of tasks stolen by this thread
  tc_counter_t         num_steals;                // Number of successful steals
  tc_counter_t         failed_steals_locked;      // # steal attempts that failed after locking
  tc_counter_t         failed_steals_unlocked;    // # steal attempts that failed before locking
  tc_counter_t         aborted_steals;            // # steal attempts that were aborted due to contention
  tc_counter_t         aborted_targets;           // # targets that were aborted due to contention
  tc_counter_t         dispersion_attempts_locked;   // failed_steals_locked during dispersion
  tc_counter_t         dispersion_attempts_unlocked; // failed_steals_unlocked during dispersion
  tc_counter_t         getcalls;                  // # of calls to get_buf
  tc_counter_t         getlocal;                  // # of calls resulting in local work found
  tc_counter_t         steal_ops_ok;              // # timed steal operations that returned work (getsteal timer)
  tc_counter_t         steal_ops_failed;          // # timed steal operations that returned none (getfail timer)
  tc_counter_t         steal_ops_ok_near;         // ... of which targeted a node-mate
  tc_counter_t         steal_ops_failed_near;
  tc_counter_t         tasks_stolen_near;         // tasks stolen from node-mates
  tc_counter_t         failed_steals_unlocked_near; // failed_steals_unlocked against node-mates
  // LAWS (E2)
  tc_counter_t         laws_bitmap_reads;         // reads of my node's bitmap
  tc_counter_t         laws_bitmap_empty;         // ... that showed no other node-mate with work
  tc_counter_t         laws_peeks;                // loads of a node-mate's steal_val before claiming
  tc_counter_t         laws_peek_miss;            // ... that showed nothing to claim (no NIC op issued)
  tc_counter_t         laws_fardir_reads;         // remote bitmap reads
  tc_counter_t         laws_fardir_empty;         // ... that showed no work on that node
  tc_counter_t         laws_blind_far;            // fallbacks to a random off-node PE
  tc_counter_t         laws_bit_writes;           // owner updates of its own bit
  tc_counter_t         laws_occ[11];              // node occupancy (tenths) seen at each bitmap read
  tc_counter_t         laws_near_skip;            // search steps that skipped my node's bitmap (laws_near_pct)
  tc_counter_t         laws_eager_clears;         // bit clears done eagerly (laws_eager)
  tc_counter_t         laws_dry_bitset;           // searches started with my bit still set (any mode)
  tc_counter_t         laws_dry_stealable;        // ... while my public portion still had unclaimed tasks
};
typedef struct tc_counters_s tc_counters_t;


/*
 * SAWS task queue implementation callbacks
 */
struct tqi_s {
  void     (*destroy)(gtc_t gtc);
  void     (*reset)(gtc_t gtc);
  int      (*get_buf)(gtc_t gtc, int priority, task_t *buf);
  int      (*add)(gtc_t gtc, task_t *task, int proc);
  task_t * (*inplace_create_and_add)(gtc_t gtc, task_class_t tclass);
  void     (*inplace_ca_finish)(gtc_t gtc, task_t *t);
  void     (*progress)(gtc_t gtc);
  int      (*tasks_avail)(gtc_t gtc);
  char*    (*queue_name)(void);
  void     (*print_stats)(gtc_t gtc);
  void     (*print_gstats)(gtc_t gtc);
};
typedef struct tqi_s tqi_t;

struct tqrbi_s {
  int      (*pop_head)(void *b, int proc, void *buf);
  int      (*pop_n_tail)(void *b, int proc, int n, void *e, int steal_vol);
  int      (*try_pop_n_tail)(void *b, int proc, int n, void *buf, int steal_vol);
  void     (*push_n_head)(void *b, int proc, void *e, int size);
  int      (*work_avail)(void *b);
};
typedef struct tqrbi_s tqrbi_t;


/*
 * SAWS Task Collection
 */
struct tc_s {
  tqi_t               cb;                         // implementation callbacks
  tqrbi_t             rcb;                        // ring buffer implementation callbacks
  gtc_qtype_t         qtype;                      // type discriminator for queue implementation
  size_t              qsize;                      // used for common allocations, clears
  int                 valid;                      // in use flag
  void               *steal_buf;                  // buffer for performing steals (allocation not on crit path)
  int                 chunk_size;                 // number of tasks we can steal at a time
  int                 max_body_size;
  int                 last_target;                // Global round robin -- remember our last target

  uint64_t           *node_bits;                  // (symmetric) node work bitmaps; node leader's copy is used:
                                                  //   [0] the far door / SAWS bit, [1] the near door (two-door queue)
  uint64_t           *my_node_bits;               // shmem_ptr to my node leader's bitmaps, or NULL
  int                 bit_set;                    // my bit's current value (owner-only writes)
  int                 bit_set_near;               // two-door queue: my near-door bit
  int                 laws_door;                  // two-door queue: doors the next claim may use (LAWS_DOOR_*)
  unsigned            laws_poll_mask;             // laws_poll rounded up to a power of two, minus one

  gtc_ldbal_cfg_t     ldbal_cfg;                  // load balancer configuration

  td_t               *td;                         // termination detection data

  void               *shared_rb;                  // ring buffer for task queue
  struct shrb_s      *inbox;                      // task inbox
  // STATISTICS:
  tc_timers_t          *timers;                    // TSC timers used for internal performance monitoring
  tc_counters_t        ct;                         // perf/stat counters

  // STATE FLAGS:
  int                 state;                       // task collection state
  int                 dispersed;                   // flag: have i recieved my first task yet?
  int                 terminated;                  // flag: has the collection terminated?
  int                 external_work_avail;         // flag: used in termination detection

  clod_t              clod;                        // common local object database
};
typedef struct tc_s tc_t;


/*
 * SAWS global context
 */
struct gtc_context_s {
  tc_t               *tcs[GTC_MAX_TC];
  int                 open[GTC_MAX_TC];
  int                 total_tcs;
  task_class_desc_t   task_class_req[GTC_MAX_TASK_CLASSES];
  int                 task_class_count;
  int                 auto_teardown;
  double              tsc_cpu_hz;                            // calibrated MHZ value for TSC timer conversion
  int                 dbglvl;
  int                 quiet;
  int                 full_timing;                           // also time the per-task path (GTC_FULL_TIMING=1)
  gtc_locality_t      loc;                                   // node membership (locality.c)
  int                 size;
  int                 rank;
  int                 allocsize;
  int                 shmallocsize;
  char                curfun[GTC_MAX_FNAMELEN];
  char                curfile[GTC_MAX_FNAMELEN];
  int                 curline;
};
typedef struct gtc_context_s gtc_context_t;


/* TC operatation status */
enum gtc_status_e {
  GtcStatusOK,
  GtcStatusError
};
typedef enum gtc_status_e gtc_status_t;

// Global variables
extern gtc_context_t *_c;
extern int gtc_is_initialized;
extern char *target_methods[GTC_NUM_TARGET_METHODS];
extern char *steal_methods[3];
extern int __gtc_marker[5];


/****  Assorted utility functions  ****/

#define MAX(X,Y) ((X) > (Y)) ? X : Y
#define MIN(X,Y) ((X) < (Y)) ? X : Y


// initialization and task collection creation -- init.c
void    gtc_ldbal_cfg_init(gtc_ldbal_cfg_t *cfg);
void    gtc_ldbal_cfg_set(gtc_t gtc, gtc_ldbal_cfg_t *cfg);
void    gtc_ldbal_cfg_get(gtc_t gtc, gtc_ldbal_cfg_t *cfg);
void    gtc_ldbal_cfg_env(gtc_ldbal_cfg_t *cfg);

gtc_context_t *gtc_init(void);
void           gtc_fini(void);
void           gtc_bthandler(int sig, siginfo_t *, void *);

// common queue operations -- common.c
gtc_t   gtc_create(int max_body_size, int chunk_size, int shrb_size, gtc_ldbal_cfg_t *ldbal_cfg, gtc_qtype_t qtype);
void    gtc_destroy(gtc_t gtc);
void    gtc_reset(gtc_t gtc);
void    gtc_process(gtc_t gtc);
void    gtc_print_config(gtc_t gtc);
void    gtc_print_stats(gtc_t gtc);
char   *gtc_queue_name(gtc_t gtc);

void    gtc_progress(gtc_t gtc);
int     gtc_add(gtc_t gtc, task_t *task, int proc);
int     gtc_tasks_avail(gtc_t gtc);
void    gtc_enable_stealing(gtc_t gtc);
void    gtc_disable_stealing(gtc_t gtc);
int     gtc_get_local_buf(gtc_t gtc, int priority, task_t *buf);
int     gtc_steal_tail(gtc_t gtc, int target);
int     gtc_try_steal_tail(gtc_t gtc, int target);
int     gtc_select_target(gtc_t gtc, gtc_vs_state_t *state);

// LAWS node work bitmap -- laws.c
void    gtc_laws_create(tc_t *tc);                 // collective
void    gtc_laws_destroy(tc_t *tc);                // collective
int     gtc_laws_select(tc_t *tc, gtc_vs_state_t *state);
void    gtc_laws_set_bit(tc_t *tc, int have_work); // owner only; writes only on change
void    gtc_laws_eager_clear(tc_t *tc);            // owner, laws_eager: nothing of mine is public
void    gtc_laws_set_near_bit(tc_t *tc, int have_work); // two-door queue: my near-door bit
task_t *gtc_get(gtc_t gtc, int priority);
void    gtc_set_external_work_avail(gtc_t gtc, int flag);
task_t *gtc_task_inplace_create_and_add(gtc_t gtc, task_class_t tclass);
void    gtc_task_inplace_create_and_add_finish(gtc_t gtc, task_t *t);

unsigned long gtc_stats_tasks_completed(gtc_t gtc);
unsigned long gtc_stats_tasks_spawned(gtc_t gtc);

// handle.c
gtc_t              gtc_handle_register(tc_t *tc);
tc_t              *gtc_handle_release(gtc_t gtc);

// task.c
task_class_t       gtc_task_class_register(int body_size, void (*cb_execute)(gtc_t gtc, task_t *descriptor));
task_t            *gtc_task_alloc(int body_size);
task_t            *gtc_task_create(task_class_t tclass);
void               gtc_task_destroy(task_t *task);
void               gtc_task_reuse(task_t *task);
#define            gtc_task_set_priority(_TASK, _PRIORITY) (_TASK)->priority = (_PRIORITY)
#define            gtc_task_set_affinity(_TASK, _AFFINITY) (_TASK)->affinity = (_AFFINITY)
void               gtc_task_set_class(task_t *task, task_class_t tclass);
task_class_t       gtc_task_get_class(task_t *task);
int                gtc_task_class_largest_body_size(void);
task_class_desc_t *gtc_task_class_lookup(task_class_t tclass);
#define            gtc_task_body_size(TSK) gtc_task_class_lookup((TSK)->task_class)->body_size
void               gtc_task_execute(gtc_t gtc, task_t *task);
#define            gtc_task_body(TSK) (&((TSK)->body))

//util.c
static struct timespec gtc_get_wtime(void);
int                eprintf(const char *format, ...);
int                gtc_dbg_printf(const char *format, ...);
int                gtc_lvl_dbg_printf(int lvl, const char *format, ...);
int                gtc_lvl_dbg_eprintf(int lvl, const char *format, ...);
double             gtc_tsc_calibrate(void);

// collection-sdc.c
gtc_t   gtc_create_sdc(gtc_t gtc, int max_body_size, int shrb_size, gtc_ldbal_cfg_t *ldbal_cfg);
void    gtc_destroy_sdc(gtc_t gtc);
void    gtc_reset_sdc(gtc_t gtc);
char   *gtc_queue_name_sdc();
void    gtc_progress_sdc();
int     gtc_tasks_avail_sdc(gtc_t gtc);
int     gtc_get_buf_sdc(gtc_t, int priority, task_t *buf);
int     gtc_add_sdc(gtc_t gtc, task_t *task, int proc);
task_t *gtc_task_inplace_create_and_add_sdc(gtc_t gtc, task_class_t tclass);
void    gtc_task_inplace_create_and_add_finish_sdc(gtc_t gtc, task_t *t);
void    gtc_print_stats_sdc(gtc_t gtc);
void    gtc_print_gstats_sdc(gtc_t gtc);
void    gtc_queue_reset_sdc(gtc_t gtc);

// collection-saws.c
gtc_t   gtc_create_saws(gtc_t gtc, int max_body_size, int shrb_size, gtc_ldbal_cfg_t *cfg);
gtc_t   gtc_create_sh(gtc_t gtc, int max_body_size, int shrb_size, gtc_ldbal_cfg_t *cfg);
void    gtc_destroy_saws(gtc_t gtc);
void    gtc_reset_saws(gtc_t gtc);
char   *gtc_queue_name_saws(void);
char   *gtc_queue_name_sh(void);
void    gtc_progress_saws(gtc_t gtc);
void    gtc_progress_sh(gtc_t gtc);
int     gtc_tasks_avail_saws(gtc_t gtc);
int     gtc_get_buf_saws(gtc_t gtc, int priority, task_t *buf);
int     gtc_add_saws(gtc_t gtc, task_t *task, int proc);
task_t *gtc_task_inplace_create_and_add_saws(gtc_t gtc, task_class_t tclass);
void    gtc_task_inplace_create_and_add_finish_saws(gtc_t gtc, task_t *);
void    gtc_print_stats_saws(gtc_t gtc);
void    gtc_print_gstats_saws(gtc_t gtc);
void    gtc_queue_reset_saws(gtc_t gtc);

// collection-laws.c (two-door queue)
gtc_t   gtc_create_laws(gtc_t gtc, int max_body_size, int shrb_size, gtc_ldbal_cfg_t *cfg);
void    gtc_destroy_laws(gtc_t gtc);
void    gtc_reset_laws(gtc_t gtc);
char   *gtc_queue_name_laws(void);
void    gtc_progress_laws(gtc_t gtc);
int     gtc_tasks_avail_laws(gtc_t gtc);
int     gtc_get_buf_laws(gtc_t gtc, int priority, task_t *buf);
int     gtc_add_laws(gtc_t gtc, task_t *task, int proc);
task_t *gtc_task_inplace_create_and_add_laws(gtc_t gtc, task_class_t tclass);
void    gtc_task_inplace_create_and_add_finish_laws(gtc_t gtc, task_t *);
void    gtc_print_stats_laws(gtc_t gtc);
void    gtc_print_gstats_laws(gtc_t gtc);


// tc-clod.c - common local object routines
clod_key_t gtc_clo_associate(gtc_t gtc, void *ptr);
void      *gtc_clo_lookup(gtc_t gtc, clod_key_t id);
void       gtc_clo_assign(gtc_t gtc, clod_key_t id, void *ptr);
void       gtc_clo_reset(gtc_t gtc);

/**
 *  gtc_mythread - gets rank of calling process
 *  @returns rank of calling process
 */
static inline long gtc_mythread(void) {
    return _c->rank;
}

/**
 *  gtc_nthreads - gets count of processors in computation
 *  @returns size of calling process
 */
static inline long gtc_nthreads(void) {
    return _c->size;
}

/**
 * gtc_barrier - convenience function for OpenSHMEM barrier
 */
static inline void gtc_barrier(void) {
  shmem_barrier_all();
}

/**
 * gtc_malloc - wrapper for malloc
 */
static inline void *gtc_malloc(size_t size) {
#ifdef SCIOTO_TRACING
  gtc_lprintf(DBGMEM,"gtc_malloc: %s of %d\n", _c->curfun, size);
#endif
  _c->allocsize += size;
  return malloc(size);
}

/**
 * gtc_calloc - wrapper for calloc
 */
static inline void *gtc_calloc(size_t nmemb, size_t size) {
#ifdef SCIOTO_TRACING
  gtc_lprintf(DBGMEM,"gtc_calloc: %s of %d\n", _c->curfun, nmemb * size);
#endif
  _c->allocsize += (nmemb * size);
  return calloc(nmemb,size);
}

/**
 * gtc_shmem_malloc - wrapper for shmem_malloc
 */
static inline void *gtc_shmem_malloc(size_t size) {
#ifdef SCIOTO_TRACING
  gtc_lprintf(DBGMEM, "gtc_shmem_malloc: %s of %d\n", _c->curfun, size);
#endif
  _c->shmallocsize += size;
  return shmem_malloc(size);
}

/**
 * gtc_calloc - wrapper for shmem_calloc
 */
static inline void *gtc_shmem_calloc(size_t nmemb, size_t size) {
#ifdef SCIOTO_TRACING
  gtc_lprintf(DBGMEM,"gtc_shmem_calloc: %s of %d\n", _c->curfun, nmemb*size);
#endif
  _c->shmallocsize += (nmemb * size);
  return shmem_calloc(nmemb,size);
}

/* timing routines */

/**
 *    pdht_get_wtime - get a wall clock time for performance analysis
 */
static inline struct timespec gtc_get_wtime() {
    struct timespec ts;
#if __APPLE__
      clock_gettime(_CLOCK_MONOTONIC, &ts);
#else
      clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
#endif // clock_gettime
          return ts;
}

static inline uint64_t gtc_get_tsctime() {
  return __rdtsc();
}

#ifdef GTC_USE_INTERNAL_TIMERS

#ifdef GTC_USE_TSC_TIMERS
#define TC_CPU_HZ                 _c->tsc_cpu_hz*(double)1e6
#define TC_INIT_ATIMER(TMR)       do { TMR.total = 0; TMR.temp = 0; TMR.last = 0; } while (0)
#define TC_START_ATIMER(TMR)      TMR.last = gtc_get_tsctime();
#define TC_STOP_ATIMER(TMR)       do {\
                                      TMR.temp = gtc_get_tsctime();\
                                      TMR.total += TMR.temp - TMR.last;\
                                    } while (0)
#define TC_INIT_TIMER(TC,TMR)       TC_INIT_ATIMER(TC->timers->TMR)
#define TC_START_TIMER(TC,TMR)      TC_START_ATIMER(TC->timers->TMR)
#define TC_STOP_TIMER(TC,TMR)       TC_STOP_ATIMER(TC->timers->TMR)
#define TC_ADD_TIMER(TC, TMR, ATMR) do {\
                                       TC->timers->TMR.total += (ATMR.temp - ATMR.last);\
                                    } while (0)

#define TC_READ_ATIMER(TMR)          TMR.total
#define TC_READ_ATIMER_M(TMR)        (TMR.total/1000000)
#define TC_READ_ATIMER_NSEC(TMR)     (double)(TC_READ_ATIMER(TMR)/(TC_CPU_HZ)) * (double)1e9
#define TC_READ_ATIMER_USEC(TMR)     (double)(TC_READ_ATIMER(TMR)/(TC_CPU_HZ)) * (double)1e6
#define TC_READ_ATIMER_MSEC(TMR)     (double)(TC_READ_ATIMER(TMR)/(TC_CPU_HZ)) * (double)1000.0
#define TC_READ_ATIMER_SEC(TMR)      (double)TC_READ_ATIMER(TMR)/(TC_CPU_HZ)

#define TC_READ_TIMER(TC,TMR)        TC_READ_ATIMER(TC->timers->TMR)
#define TC_READ_TIMER_M(TC,TMR)      TC_READ_ATIMER_M(TC->timers->TMR)
#define TC_READ_TIMER_NSEC(TC,TMR)   TC_READ_ATIMER_NSEC(TC->timers->TMR)
#define TC_READ_TIMER_USEC(TC,TMR)   TC_READ_ATIMER_USEC(TC->timers->TMR)
#define TC_READ_TIMER_MSEC(TC,TMR)   TC_READ_ATIMER_MSEC(TC->timers->TMR)
#define TC_READ_TIMER_SEC(TC,TMR)    TC_READ_ATIMER_SEC(TC->timers->TMR)

#else // GTC_USE_TSC_TIMERS

#define TC_INIT_ATIMER(TMR) do { TMR.total.tv_sec = 0; TMR.total.tv_nsec = 0; } while (0)
#define TC_START_ATIMER(TMR) TMR.last   = gtc_get_wtime();
#define TC_STOP_ATIMER(TMR) do {\
                                  TMR.temp = gtc_get_wtime();\
                                  TMR.total.tv_sec += (TMR.temp.tv_sec - TMR.last.tv_sec);\
                                  TMR.total.tv_nsec += (TMR.temp.tv_nsec - TMR.last.tv_nsec);\
                                } while (0)
// TC_READ_TIMER returns elapsed time in nanoseconds
#define TC_READ_ATIMER(TMR)       (double)((1000000000L * (TMR.total.tv_sec)) + TMR.total.tv_nsec)
#define TC_READ_ATIMER_M(TMR)     ((uint64_t)TC_READ_ATIMER(TMR))/1000000
#define TC_READ_ATIMER_USEC(TMR)  TC_READ_ATIMER(TMR)/1000.0
#define TC_READ_ATIMER_MSEC(TMR)  (double)(TC_READ_ATIMER(TMR)/(double)1e6)
#define TC_READ_ATIMER_SEC(TMR)   (double)(TC_READ_ATIMER(TMR)/(double)1e9)
#define TC_INIT_TIMER(TC,TMR)     TC_INIT_ATIMER(TC->timers->TMR)
#define TC_START_TIMER(TC,TMR)    TC_START_ATIMER(TC->timers->TMR)
#define TC_STOP_TIMER(TC,TMR)     TC_STOP_ATIMER(TC->timers->TMR)
#define TC_READ_TIMER(TC,TMR)     TC_READ_ATIMER(TC->timers->TMR)
#define TC_ADD_TIMER(TC, TMR, ATMR) do {\
                                       TC->timers->TMR.total.tv_sec  += (ATMR.temp.tv_sec  - ATMR.last.tv_sec);\
                                       TC->timers->TMR.total.tv_nsec += (ATMR.temp.tv_nsec - ATMR.last.tv_nsec);\
                                   } while (0)

#define TC_READ_TIMER_M(TC,TMR)     TC_READ_ATIMER_M(TC->timers->TMR)
#define TC_READ_TIMER_USEC(TC,TMR)  TC_READ_TIMER(TC,TMR)/1000.0
#define TC_READ_TIMER_MSEC(TC,TMR)  TC_READ_TIMER(TC,TMR)/(double)1e6
#define TC_READ_TIMER_SEC(TC,TMR)   TC_READ_TIMER(TC,TMR)/(double)1e9

#endif // GTC_USE_TSC_TIMERS

#else // GTC_USE_INTERNAL_TIMERS
  #define TC_START_TIMER(TC,TMR)
  #define TC_STOP_TIMER(TC,TMR)
  #define TC_READ_TIMER(TC,TMR)      0

  #define TC_READ_TIMER_USEC(TC,TMR) 0
  #define TC_READ_TIMER_MSEC(TC,TMR) 0
  #define TC_READ_TIMER_SEC(TC,TMR)  0
#endif // GTC_USE_INTERNAL_TIMERS

/* Per-task-path timers (get_buf, progress, add, reclaim, ensure) run on every task.
 * Two TSC reads per call cost ~7% on UTS, so they are off unless GTC_FULL_TIMING=1.
 * Event timers (steals, release, reacquire, search, passive) are always on. */
#define TC_START_HTIMER(TC,TMR) do { if (_c->full_timing) { TC_START_TIMER(TC,TMR); } } while (0)
#define TC_STOP_HTIMER(TC,TMR)  do { if (_c->full_timing) { TC_STOP_TIMER(TC,TMR);  } } while (0)

#ifdef __cplusplus
}
#endif
