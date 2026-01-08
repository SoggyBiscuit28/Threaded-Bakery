//############## LLM Generated Code Begins ##############
// main.c  (fixed)
// Compile: gcc -O2 -std=c11 -pthread main.c -o bakery
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdarg.h>
#include <pthread.h>
#include <semaphore.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>

// --------------------- Timing helpers ---------------------
static struct timespec T0;

static void sem_wait_unintr(sem_t *s) {
    while (sem_wait(s) == -1 && errno == EINTR) { /* retry */ }
}

static long now_secs(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    long s = t.tv_sec - T0.tv_sec;
    if (t.tv_nsec < T0.tv_nsec) s -= 1;
    return s < 0 ? 0 : s;
}

static void sleep_until_sec(long target) {
    while (1) {
        long n = now_secs();
        if (n >= target) return;
        sleep((unsigned)(target - n));
    }
}

static void sleep_s(int s) {
    struct timespec ts = { .tv_sec = s, .tv_nsec = 0 };
    nanosleep(&ts, NULL);
}

// sleep to the *next* whole-second tick (for “bake next tick” rule)
static void sleep_to_next_tick(void) {
    sleep_until_sec(now_secs() + 1);
}

static pthread_mutex_t print_mtx = PTHREAD_MUTEX_INITIALIZER;
static void log_line(const char *fmt, ...) {
    pthread_mutex_lock(&print_mtx);
    printf("%ld ", now_secs());
    va_list ap; va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
    pthread_mutex_unlock(&print_mtx);
}

// --------------------- Queues ---------------------
typedef struct Customer Customer;

typedef struct QNode {
    Customer *c;
    struct QNode *next;
} QNode;

typedef struct {
    QNode *head, *tail;
    int sz;
} Queue;

static void q_init(Queue *q){ q->head=q->tail=NULL; q->sz=0; }
static bool q_empty(Queue *q){ return q->sz==0; }
static void q_push(Queue *q, Customer *c){
    QNode *n = (QNode*)malloc(sizeof(QNode));
    n->c = c; n->next = NULL;
    if (!q->tail) q->head=q->tail=n;
    else { q->tail->next=n; q->tail=n; }
    q->sz++;
}
static Customer* q_pop(Queue *q){
    if (!q->head) return NULL;
    QNode *n = q->head;
    q->head = n->next;
    if (!q->head) q->tail = NULL;
    Customer *c = n->c;
    free(n);
    q->sz--;
    return c;
}

// --------------------- Globals & synchronization ---------------------
#define NUM_CHEFS 4

static sem_t shop_capacity;    // 25
static sem_t sofa_seats;       // 4
static sem_t ovens;            // 4
static sem_t cash_register;    // 1

static Queue sofa_q;
static Queue standing_q;
static Queue payment_q;

static pthread_mutex_t sofa_mtx     = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t standing_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t payment_mtx  = PTHREAD_MUTEX_INITIALIZER;

static pthread_mutex_t work_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  work_cv  = PTHREAD_COND_INITIALIZER;

static pthread_mutex_t state_mtx = PTHREAD_MUTEX_INITIALIZER;
static int customers_total = 0;
static int customers_left  = 0;
static bool input_done = false;

// --------------------- Customer struct ---------------------
struct Customer {
    int id;
    int arrival;

    pthread_t th;

    pthread_mutex_t mtx;
    pthread_cond_t  cv_can_sit;
    pthread_cond_t  cv_start_baking;
    pthread_cond_t  cv_bake_done;
    pthread_cond_t  cv_payment_accepted;

    bool can_sit;
    bool start_baking;
    bool bake_done;
    bool payment_accepted;
};

// --------------------- Customer helpers ---------------------
static void enqueue_sofa(Customer *c) {
    pthread_mutex_lock(&sofa_mtx);
    q_push(&sofa_q, c);
    pthread_mutex_unlock(&sofa_mtx);

    pthread_mutex_lock(&work_mtx);
    pthread_cond_broadcast(&work_cv);
    pthread_mutex_unlock(&work_mtx);
}

static void enqueue_payment(Customer *c) {
    pthread_mutex_lock(&payment_mtx);
    q_push(&payment_q, c);
    pthread_mutex_unlock(&payment_mtx);

    pthread_mutex_lock(&work_mtx);
    pthread_cond_broadcast(&work_cv);
    pthread_mutex_unlock(&work_mtx);
}

// --------------------- Customer thread ---------------------
static void *customer_main(void *arg) {
    Customer *c = (Customer*)arg;

    sleep_until_sec(c->arrival);

    if (sem_trywait(&shop_capacity) != 0) {
        log_line("Customer %d leaves (shop full)", c->id);
        pthread_mutex_lock(&state_mtx);
        customers_left--;
        pthread_mutex_unlock(&state_mtx);
        pthread_mutex_lock(&work_mtx);
        pthread_cond_broadcast(&work_cv);
        pthread_mutex_unlock(&work_mtx);
        return NULL;
    }
    log_line("Customer %d enters", c->id);
    sleep_s(1);

    if (sem_trywait(&sofa_seats) == 0) {
        log_line("Customer %d sits", c->id);
        sleep_s(1);
        enqueue_sofa(c);
    } else {
        pthread_mutex_lock(&standing_mtx);
        q_push(&standing_q, c);
        pthread_mutex_unlock(&standing_mtx);

        // log_line("Customer %d stands", c->id);
        sleep_s(1);

        pthread_mutex_lock(&c->mtx);
        while (!c->can_sit) pthread_cond_wait(&c->cv_can_sit, &c->mtx);
        pthread_mutex_unlock(&c->mtx);

        log_line("Customer %d sits", c->id);
        sleep_s(1);
        enqueue_sofa(c);
    }

    pthread_mutex_lock(&c->mtx);
    while (!c->start_baking) pthread_cond_wait(&c->cv_start_baking, &c->mtx);
    pthread_mutex_unlock(&c->mtx);

    log_line("Customer %d requests cake", c->id);
    sleep_s(1); // customer side of the pair

    pthread_mutex_lock(&c->mtx);
    while (!c->bake_done) pthread_cond_wait(&c->cv_bake_done, &c->mtx);
    pthread_mutex_unlock(&c->mtx);

    log_line("Customer %d pays", c->id);
    sleep_s(1);
    enqueue_payment(c);

    pthread_mutex_lock(&c->mtx);
    while (!c->payment_accepted) pthread_cond_wait(&c->cv_payment_accepted, &c->mtx);
    pthread_mutex_unlock(&c->mtx);

    log_line("Customer %d leaves", c->id);
    sleep_s(1);

    // seat handoff / release
    pthread_mutex_lock(&sofa_mtx);
    Customer *handoff = NULL;
    pthread_mutex_lock(&standing_mtx);
    if (!q_empty(&standing_q)) handoff = q_pop(&standing_q);
    pthread_mutex_unlock(&standing_mtx);

    if (handoff) {
        pthread_mutex_lock(&handoff->mtx);
        handoff->can_sit = true;                 // reserve seat to this stander
        pthread_cond_signal(&handoff->cv_can_sit);
        pthread_mutex_unlock(&handoff->mtx);
    } else {
        sem_post(&sofa_seats);                   // truly free a seat
    }
    pthread_mutex_unlock(&sofa_mtx);

    sem_post(&shop_capacity);

    pthread_mutex_lock(&state_mtx);
    customers_left--;
    pthread_mutex_unlock(&state_mtx);

    pthread_mutex_lock(&work_mtx);
    pthread_cond_broadcast(&work_cv);
    pthread_mutex_unlock(&work_mtx);

    return NULL;
}

// --------------------- Chef thread ---------------------
typedef struct { int id; } ChefArg;

static void *chef_main(void *arg) {
    int chef_id = ((ChefArg*)arg)->id;

    while (1) {
        pthread_mutex_lock(&state_mtx);
        bool done = input_done && (customers_left == 0);
        pthread_mutex_unlock(&state_mtx);
        if (done) break;

        // Priority 1: payments
        Customer *pc = NULL;
        pthread_mutex_lock(&payment_mtx);
        if (!q_empty(&payment_q)) pc = q_pop(&payment_q);
        pthread_mutex_unlock(&payment_mtx);

        if (pc) {
            sem_wait_unintr(&cash_register);
            log_line("Chef %d accepts payment for Customer %d", chef_id, pc->id);
            sleep_s(2);
            pthread_mutex_lock(&pc->mtx);
            pc->payment_accepted = true;
            pthread_cond_signal(&pc->cv_payment_accepted);
            pthread_mutex_unlock(&pc->mtx);
            sem_post(&cash_register);
            continue;
        }

        // Priority 2: baking (defer baking to next tick)
        Customer *sc = NULL;
        pthread_mutex_lock(&sofa_mtx);
        if (!q_empty(&sofa_q)) sc = q_pop(&sofa_q);
        pthread_mutex_unlock(&sofa_mtx);

        if (sc) {
            // notify customer immediately …
            pthread_mutex_lock(&sc->mtx);
            sc->start_baking = true;
            pthread_cond_signal(&sc->cv_start_baking);
            pthread_mutex_unlock(&sc->mtx);

            // … but start the actual bake at the NEXT tick
            sleep_to_next_tick();

            sem_wait_unintr(&ovens);
            log_line("Chef %d bakes for Customer %d", chef_id, sc->id);
            sleep_s(2);
            pthread_mutex_lock(&sc->mtx);
            sc->bake_done = true;
            pthread_cond_signal(&sc->cv_bake_done);
            pthread_mutex_unlock(&sc->mtx);
            sem_post(&ovens);
            continue;
        }

        // No work: short timed wait (FIXED signature: needs mutex + absolute time)
        pthread_mutex_lock(&work_mtx);
        struct timespec t;
        clock_gettime(CLOCK_REALTIME, &t);      // condvar default clock is REALTIME
        t.tv_nsec += 100000000L;                // +100ms
        if (t.tv_nsec >= 1000000000L) { t.tv_sec++; t.tv_nsec -= 1000000000L; }
        pthread_cond_timedwait(&work_cv, &work_mtx, &t);
        pthread_mutex_unlock(&work_mtx);
    }
    return NULL;
}

// --------------------- Input parsing ---------------------
typedef struct { int ts; int id; } Arrival;
static int cmp_arrival(const void *a, const void *b) {
    const Arrival *x = (const Arrival*)a, *y = (const Arrival*)b;
    if (x->ts != y->ts) return (x->ts < y->ts) ? -1 : 1;
    return (x->id < y->id) ? -1 : (x->id > y->id);
}

int main(void) {
    Arrival *arr = NULL; size_t cap = 0, len = 0;
    char buf[256];
    while (fgets(buf, sizeof buf, stdin)) {
        size_t L = strlen(buf);
        while (L && (buf[L-1]=='\n' || buf[L-1]=='\r')) buf[--L]=0;
        if (!L) continue;
        if (strcmp(buf, "<EOF>") == 0) break;

        int ts=0, id=0;
        if (sscanf(buf, "%d Customer %d", &ts, &id) == 2) {
            if (len == cap) { cap = cap ? cap*2 : 32; arr = realloc(arr, cap*sizeof(*arr)); }
            arr[len].ts = ts; arr[len].id = id; len++;
        }
    }
    qsort(arr, len, sizeof(Arrival), cmp_arrival);

    customers_total = (int)len;
    customers_left  = (int)len;

    sem_init(&shop_capacity, 0, 25);
    sem_init(&sofa_seats,   0, 4);
    sem_init(&ovens,        0, 4);
    sem_init(&cash_register,0, 1);

    q_init(&sofa_q); q_init(&standing_q); q_init(&payment_q);

    // Set T0 to current time, then adjust it backwards by first customer's arrival
    // This makes now_secs() return the first customer's arrival time immediately
    clock_gettime(CLOCK_MONOTONIC, &T0);
    if (len > 0 && arr[0].ts > 0) {
        T0.tv_sec -= arr[0].ts;    // Shift T0 back so first customer arrives "now"
        // T0.tv_sec++;  //adding a 1 sec delay to avoid 0 sec arrival time
    }

    pthread_t chef_th[NUM_CHEFS];
    ChefArg chef_arg[NUM_CHEFS];
    for (int i=0;i<NUM_CHEFS;i++){
        chef_arg[i].id = i+1;
        pthread_create(&chef_th[i], NULL, chef_main, &chef_arg[i]);
    }

    Customer *cust = calloc(len, sizeof(Customer));
    for (size_t i=0;i<len;i++) {
        cust[i].id = arr[i].id; cust[i].arrival = arr[i].ts;
        pthread_mutex_init(&cust[i].mtx, NULL);
        pthread_cond_init(&cust[i].cv_can_sit, NULL);
        pthread_cond_init(&cust[i].cv_start_baking, NULL);
        pthread_cond_init(&cust[i].cv_bake_done, NULL);
        pthread_cond_init(&cust[i].cv_payment_accepted, NULL);
        cust[i].can_sit = false;
        cust[i].start_baking = false;
        cust[i].bake_done = false;
        cust[i].payment_accepted = false;
        pthread_create(&cust[i].th, NULL, customer_main, &cust[i]);
    }

    pthread_mutex_lock(&state_mtx); input_done = true; pthread_mutex_unlock(&state_mtx);
    pthread_mutex_lock(&work_mtx); pthread_cond_broadcast(&work_cv); pthread_mutex_unlock(&work_mtx);

    for (size_t i=0;i<len;i++) pthread_join(cust[i].th, NULL);

    pthread_mutex_lock(&work_mtx); pthread_cond_broadcast(&work_cv); pthread_mutex_unlock(&work_mtx);
    for (int i=0;i<NUM_CHEFS;i++) pthread_join(chef_th[i], NULL);

    sem_destroy(&shop_capacity); sem_destroy(&sofa_seats); sem_destroy(&ovens); sem_destroy(&cash_register);
    free(cust); free(arr);
    return 0;
}
//############## LLM Generated Code Ends ################
