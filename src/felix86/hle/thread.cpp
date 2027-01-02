#include <atomic>
#include <csignal>
#include <dlfcn.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/futex.h>
#include <sys/mman.h>
#include <sys/personality.h>
#include <sys/poll.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/rseq.h>
#include <sys/syscall.h>
#include "felix86/common/exit.hpp"
#include "felix86/common/global.hpp"
#include "felix86/common/log.hpp"
#include "felix86/common/qsbr.hpp"
#include "felix86/common/state.hpp"
#include "felix86/common/types.hpp"
#include "felix86/common/utility.hpp"
#include "felix86/hle/fd.hpp"
#include "felix86/hle/filesystem.hpp"
#include "felix86/hle/mmap.hpp"
#include "felix86/hle/signals.hpp"
#include "felix86/hle/thread.hpp"
#include "felix86/v2/recompiler.hpp"

extern "C" {
void je_jemalloc_prefork();
void je_jemalloc_postfork_parent();
void je_jemalloc_postfork_child();
}

constexpr static size_t host_stack_size = 8 * 1024 * 1024;

static void pthread_handler_impl(void* args, void* host_stack) {
    u32* finished;
    CloneArgs clone_args;
    {
        // Since this handler needs a pointer, and we pass a pointer to a stack variable,
        // we need to copy it and only allow the parent discard it when we're done.
        CloneArgs* copy_me = (CloneArgs*)args;
        clone_args = *copy_me;
        finished = &copy_me->new_tid;
    }

    const bool use_shared_cache = (clone_args.guest_flags & CLONE_THREAD) && clone_args.parent_state->recompiler->hasSharedCache();
    ThreadState* state = ThreadState::Create(clone_args.parent_state, use_shared_cache);
    state->host_stack = host_stack;
    bool trace_clone = state->ptrace_data.constants.flags & PTRACE_O_TRACECLONE;
    if (!trace_clone) {
        state->ptrace_data.constants.tracer_pid = 0;
        state->ptrace_data.constants.flags = 0;
    }

    if (clone_args.guest_flags & CLONE_SIGHAND) {
        // If CLONE_SIGHAND is set, the child and the parent share the same signal handler table
        ASSERT(clone_args.guest_flags & CLONE_VM);
        state->signal_table = clone_args.parent_state->signal_table;
    } else {
        // otherwise it gets a copy
        state->signal_table = SignalHandlerTable::create(clone_args.parent_state->signal_table);
    }

    // pthread_create may trample our signal handlers because it uses them for setxid/cancel but since
    // we don't care about those we'll trample them back with the guest signal handlers
    RegisteredSignal* sig32 = SignalHandlerTable::getRegisteredSignal(state->signal_table, 32);
    RegisteredSignal* sig33 = SignalHandlerTable::getRegisteredSignal(state->signal_table, 33);
    Signals::registerSignalHandler(state, 32, sig32->func, sig32->mask, sig32->flags, sig32->restorer);
    Signals::registerSignalHandler(state, 33, sig33->func, sig33->mask, sig33->flags, sig33->restorer);

    Signals::sigprocmask(state, SIG_SETMASK, &state->signal_mask, nullptr);

    int tid = gettid();
    if (clone_args.guest_flags & CLONE_CHILD_SETTID && clone_args.child_tid) {
        *clone_args.child_tid = tid;
    }

    if (clone_args.guest_flags & CLONE_PARENT_SETTID && clone_args.parent_tid) {
        *clone_args.parent_tid = tid;
    }

    if (clone_args.guest_flags & CLONE_CHILD_CLEARTID) {
        state->clear_tid_address = clone_args.child_tid;
    }

    state->ctx.gprs[X86_REF_RAX] = 0; // return value
    state->ctx.rip = clone_args.new_rip;
    state->ctx.gprs[X86_REF_RSP] = clone_args.new_rsp;
    state->thread = clone_args.new_thread;

    if (clone_args.guest_flags & CLONE_SETTLS) {
        state->SetTLS(clone_args.new_tls);
    }

    // A child process created via fork(2) inherits a
    // copy of its parent's alternate signal stack settings.  The same
    // is also true for a child process created using clone(2), unless
    // the clone flags include CLONE_VM and do not include CLONE_VFORK,
    // in which case any alternate signal stack that was established in
    // the parent is disabled in the child process.
    if ((clone_args.guest_flags & CLONE_VM) && !(clone_args.guest_flags & CLONE_VFORK)) {
        state->alt_stack = {};
    }

    // Once we are finished with initialization we can signal to the parent thread that we are done
    std::atomic_signal_fence(std::memory_order_seq_cst); // Don't let the compiler reorder the copy after this fence
    __atomic_store_n(finished, tid, __ATOMIC_SEQ_CST);

    LOG("Thread %d started", tid);
    if (Ptrace::is_traced(state) && trace_clone) {
        int sig = SIGSTOP;
        siginfo_t info;
        memset(&info, 0, sizeof(siginfo_t));
        Ptrace::raise_stop(StopType::SignalDeliveryStop, sig, &info);
        if (sig != 0) {
            WARN("Clone SIGSTOP not skipped: %d", sig);
        }
    }

    Threads::StartThread(state);
    UNREACHABLE();
}

#ifdef __riscv
__attribute__((naked)) static void run_on_stack(void* args, u8* stack_top, void (*func)(void*, void*), void* host_stack) {
    asm volatile(R"(
        mv sp, a1
        mv a1, a3
        jr a2
    )");
}
#else
static void run_on_stack(void* args, u8* stack_top, void (*func)(void*, void*), void* host_stack) {
    UNREACHABLE();
}
#endif

[[noreturn]] static void start_on_host_stack(void* args, void (*func)(void*, void*)) {
    u8* host_stack = (u8*)mmap(nullptr, host_stack_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_STACK, -1, 0);
    ASSERT(host_stack != MAP_FAILED);
    run_on_stack(args, host_stack + host_stack_size, func, host_stack);
    UNREACHABLE();
}

static void* pthread_handler(void* args) {
    start_on_host_stack(args, pthread_handler_impl);
}

void Threads::StartMainThread(ThreadState* state) {
    start_on_host_stack(state, [](void* args, void* host_stack) {
        auto* main_state = static_cast<ThreadState*>(args);
        main_state->host_stack = host_stack;
        StartThread(main_state);
        UNREACHABLE();
    });
}

static int clone_handler(void* args) {
    start_on_host_stack(args, pthread_handler_impl);
}

#ifndef CLONE_CLEAR_SIGHAND
#define CLONE_CLEAR_SIGHAND 0x100000000ULL
#endif

#ifndef CLONE_INTO_CGROUP
#define CLONE_INTO_CGROUP 0x200000000ULL
#endif

static std::string flags_to_string(u64 f) {
#define add(x)                                                                                                                                       \
    if (f & x) {                                                                                                                                     \
        flags += #x ", ";                                                                                                                            \
    }

    std::string flags;
    add(CLONE_VM);
    add(CLONE_FS);
    add(CLONE_FILES);
    add(CLONE_SIGHAND);
    add(CLONE_PIDFD);
    add(CLONE_PTRACE);
    add(CLONE_VFORK);
    add(CLONE_PARENT);
    add(CLONE_THREAD);
    add(CLONE_NEWNS);
    add(CLONE_SYSVSEM);
    add(CLONE_SETTLS);
    add(CLONE_PARENT_SETTID);
    add(CLONE_CHILD_CLEARTID);
    add(CLONE_DETACHED);
    add(CLONE_UNTRACED);
    add(CLONE_CHILD_SETTID);
    add(CLONE_NEWCGROUP);
    add(CLONE_NEWUTS);
    add(CLONE_NEWIPC);
    add(CLONE_NEWUSER);
    add(CLONE_NEWPID);
    add(CLONE_NEWNET);
    add(CLONE_IO);
    add(CLONE_CLEAR_SIGHAND);
    add(CLONE_INTO_CGROUP);

    // Make sure we didn't miss any flags that are added in the future
    u64 mask = (0x200000000ULL << 1) - 1;
    ASSERT((f & ~mask) == 0);

    if (!flags.empty()) {
        // Remove the last ", "
        flags.pop_back();
        flags.pop_back();
    }

    return flags;
}

struct GlibcFieldDescriptor {
    u32 size_in_bits;
    u32 element_count;
    u32 offset;
};

static_assert(sizeof(GlibcFieldDescriptor) == 12);

struct TLSDonor {
    void* stack_pointer;
    void* thread_pointer;
    void* (*handler)(void*);
    const GlibcFieldDescriptor* tid_descriptor;
    pid_t* cached_tid;
    pid_t tid;
    int alive;
};

static_assert(offsetof(TLSDonor, stack_pointer) == 0);
static_assert(offsetof(TLSDonor, thread_pointer) == 8);
static_assert(offsetof(TLSDonor, handler) == 16);

#ifdef __riscv
__attribute__((naked)) static void* tls_donor_trampoline(void* donor) {
    asm volatile(R"(
        sd sp, 0(a0)
        sd tp, 8(a0)
        ld t0, 16(a0)
        jr t0
    )");
}
#else
static void* tls_donor_trampoline(void* donor) {
    UNREACHABLE();
}
#endif

static void* tls_donor_handler(void* arg) {
    TLSDonor* donor = (TLSDonor*)arg;
    donor->tid = gettid();
    // Try to set cached_tid, if we successfully got tid_descriptor, so we can change the cached TID in the TLS
    // This should not fail in glibc but may not work in other libcs, which we don't currently support
    if (donor->tid_descriptor && donor->tid_descriptor->size_in_bits == sizeof(pid_t) * CHAR_BIT) {
        pid_t* cached_tid = (pid_t*)((u8*)pthread_self() + donor->tid_descriptor->offset);
        if (*cached_tid == donor->tid) {
            donor->cached_tid = cached_tid;
        }
    }
    syscall(SYS_set_tid_address, &donor->alive);
    syscall(SYS_exit, 0);
    UNREACHABLE();
}

// Even when the kernel writes to our donor.alive via CLONE_CHILD_CLEARTID, the thread will continue to exist for a short
// while after. We can kill it with signal == 0 to check if its alive, wait for it to be fully removed.
// If we didn't do that, syscalls that assume you have no other threads (e.g. unshare) could fail even tho the thread is supposed
// to be dead. So we wait until the thread truly no longer exists.
// There's no better way in Linux versions we want to support to do this (e.g. waitpid isn't an option, we aren't the parent of the pthread)
// In Linux 6.9 there's pidfd_open with PIDFD_THREAD + poll but we still support SpacemiT K1 and those come with older kernels
static void wait_until_thread_is_gone(pid_t tid) {
    auto thread_exists = [](pid_t tid) { return syscall(SYS_tgkill, getpid(), tid, 0) == 0; };
    while (thread_exists(tid)) {
        usleep(10);
    }
}

static int create_tls_donor(ThreadState* state, TLSDonor& donor) {
    void* stack = mmap(nullptr, tls_donor_stack_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_STACK, -1, 0);
    if (stack == MAP_FAILED) {
        return errno;
    }

    donor = {};
    donor.handler = tls_donor_handler;
    // This value can tell us where the cached TID exists inside the TLS, so we can change it when we donate
    // the TLS to a new process
    donor.tid_descriptor = (const GlibcFieldDescriptor*)dlsym(RTLD_DEFAULT, "_thread_db_pthread_tid");
    donor.alive = 1;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstack(&attr, stack, tls_donor_stack_size);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    state->ptrace_data.stop_info.tls_donor_stack = (u64)stack;
    pthread_t thread;
    int error = pthread_create(&thread, &attr, tls_donor_trampoline, &donor);
    pthread_attr_destroy(&attr);
    if (error == 0) {
        while (__atomic_load_n(&donor.alive, __ATOMIC_SEQ_CST) != 0) {
            syscall(SYS_futex, &donor.alive, FUTEX_WAIT, 1, nullptr, nullptr, 0);
        }
        wait_until_thread_is_gone(donor.tid);
    }
    state->ptrace_data.stop_info.tls_donor_stack = 0;

    if (error != 0) {
        ::munmap(stack, tls_donor_stack_size);
        return error;
    }

    // Manually uncache the rseq cpuid as it won't be right on the cloned process
    if (__rseq_size != 0) {
        struct rseq* area = (struct rseq*)((u8*)donor.thread_pointer + __rseq_offset);
        area->cpu_id_start = 0;
        area->cpu_id = RSEQ_CPU_ID_UNINITIALIZED;
    }

    return 0;
}

static int clone_with_pthread(CloneArgs& host_clone_args) {
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, PTHREAD_STACK_MIN);
    pthread_t thread;
    int error = pthread_create(&thread, &attr, pthread_handler, &host_clone_args);
    pthread_attr_destroy(&attr);
    if (error == 0) {
        pthread_detach(thread);
    }
    return error;
}

static int clone_with_guest_flags(ThreadState* state, CloneArgs& host_clone_args) {
    WARN("Running clone with uncommon flags: %s", flags_to_string(host_clone_args.guest_flags).c_str());

    u64 full = -1ull;
    u64 old_mask;
    ASSERT(syscall(SYS_rt_sigprocmask, SIG_SETMASK, &full, &old_mask, sizeof(u64)) == 0);

    // Create a pthread so that the system's glibc creates a valid TLS, and then steal that TLS and pass it to our
    // actual process. The thing is that the actual cloned process may want flags that pthread_create doesn't pass.
    // In the past we would use a custom glibc and change those flags, but that's not that great of an idea and probably
    // pisses off packaging people so we migrated to this.
    TLSDonor donor;
    int error = create_tls_donor(state, donor);
    if (error == 0) {
        u64 host_flags = host_clone_args.guest_flags & ~(u64)(CLONE_PARENT_SETTID | CLONE_CHILD_SETTID | CLONE_CHILD_CLEARTID);
        host_flags |= CLONE_SETTLS;
        if (donor.cached_tid) {
            host_flags |= CLONE_CHILD_SETTID | CLONE_CHILD_CLEARTID;
        }

        pid_t* pidfd = host_clone_args.guest_flags & CLONE_PIDFD ? host_clone_args.parent_tid : nullptr;
        if (clone(clone_handler, donor.stack_pointer, (int)host_flags, &host_clone_args, pidfd, donor.thread_pointer, donor.cached_tid) < 0) {
            error = errno;
        }
    }

    ASSERT(syscall(SYS_rt_sigprocmask, SIG_SETMASK, &old_mask, nullptr, sizeof(u64)) == 0);
    return error;
}

static long CloneMe(CloneArgs& host_clone_args) {
    ASSERT(host_clone_args.guest_flags & CLONE_VM);
    ASSERT(!(host_clone_args.guest_flags & CLONE_VFORK)); // should be handled in a vfork handler
    u64 pthread_create_flags =
        CLONE_VM | CLONE_FS | CLONE_FILES | CLONE_SYSVSEM | CLONE_SIGHAND | CLONE_THREAD | CLONE_SETTLS | CLONE_PARENT_SETTID | CLONE_CHILD_CLEARTID;

    if ((host_clone_args.guest_flags & CLONE_PIDFD) && (host_clone_args.guest_flags & (CLONE_PARENT_SETTID | CLONE_DETACHED))) {
        return -EINVAL;
    }

    // Seems like Zenity passes CLONE_DETACHED which is an ignored flag in `clone`
    // Since it would ruin our guest_flags == pthread_create_flags comparison, we just remove it from the flag set here
    host_clone_args.guest_flags &= ~CLONE_DETACHED;

    ThreadState* state = ThreadState::Get();
    bool trace_clone = state->ptrace_data.constants.flags & PTRACE_O_TRACECLONE;
    state->ptrace_data.stop_info.in_clone = true;
    int error =
        host_clone_args.guest_flags == pthread_create_flags ? clone_with_pthread(host_clone_args) : clone_with_guest_flags(state, host_clone_args);
    if (error != 0) {
        state->ptrace_data.stop_info.in_clone = false;
        return -error;
    }

    // Wait for the pthread_handler to finish initialization and set this flag
    while (!__atomic_load_n(&host_clone_args.new_tid, __ATOMIC_SEQ_CST))
        ;
    state->ptrace_data.stop_info.in_clone = false;

    if (Ptrace::is_traced(state) && trace_clone) {
        int sig = SIGTRAP;
        siginfo_t info;
        memset(&info, 0, sizeof(siginfo_t));
        Ptrace::raise_stop(StopType::EventStop, sig, &info, PTRACE_EVENT_CLONE, host_clone_args.new_tid);
    }

    return host_clone_args.new_tid;
}

static long ForkMe(CloneArgs& host_clone_args) {
    // If the child_stack argument is NULL, we need to handle it specially. The `clone` function can't take a null child_stack, we have to use
    // the syscall. Per the clone man page: Another difference for sys_clone is that the child_stack argument may be zero, in which case
    // copy-on-write semantics ensure that the child gets separate copies of stack pages when either process modifies the stack. In this case,
    // for correct operation, the CLONE_VM option should not be specified.
    ASSERT(!(host_clone_args.guest_flags & CLONE_VM));
    ASSERT(!(host_clone_args.guest_flags & CLONE_VFORK));
    int parent_pid = getpid();
    pid_t parent_tid = gettid();
    ThreadState* state = ThreadState::Get();
    u64 parent_flags = state->ptrace_data.constants.flags;
    bool trace_fork = parent_flags & PTRACE_O_TRACEFORK;
    // By setting ThreadState to null temporarily the tracer will know to skip the SIGSTOP the child starts with which will be re-raised
    // with raise_stop later after everything is initialized
    state->ptrace_data.stop_info.in_clone = true;
    // We don't need to block signals here, as nothing in signal handlers will lock (won't run malloc or lock these)
    // when we aren't in JIT code
    g_process_globals.before_fork();
    je_jemalloc_prefork();
    long ret = syscall(SYS_clone, host_clone_args.guest_flags & ~CLONE_SETTLS, nullptr, host_clone_args.parent_tid, nullptr,
                       host_clone_args.child_tid); // args are flipped in syscall
    if (ret == 0) {
        je_jemalloc_postfork_child();
        g_process_globals.after_fork_child();
    } else {
        je_jemalloc_postfork_parent();
        g_process_globals.after_fork_parent();
    }
    state->ptrace_data.stop_info.in_clone = false;
    ASSERT(ret >= 0);

    long result;
    if (ret == 0) {
        // Start the child at the instruction after the syscall
        result = 0;
        // Destroy all states except the current state
        ASSERT(std::erase(g_process_globals.states, state) == 1);
        state->thread_stats = nullptr;
        g_process_globals.initialize(); // New memory space, reinitialize the process globals
        state->thread_stats = g_process_globals.shm_manager.addThread(gettid());
        g_process_globals.states.push_back(state);

        if (host_clone_args.new_rsp) {
            state->ctx.gprs[X86_REF_RSP] = host_clone_args.new_rsp;
        }

        int pid = getpid();
        state->ptrace_data.constants.my_tgid = pid;
        state->ptrace_data.constants.my_tid = gettid();
        state->ptrace_data.constants.parent_tid = parent_tid;
        if (!trace_fork) {
            state->ptrace_data.constants.tracer_pid = 0;
            state->ptrace_data.constants.flags = 0;
        }

        if (host_clone_args.guest_flags & CLONE_SETTLS) {
            state->SetTLS(host_clone_args.new_tls);
        }

        // it's fine to just return to felix86_syscall, which will set the result to 0 and continue execution
        // in this new process
        SIGLOG("%d forked to %d", parent_pid, pid);

        if (Ptrace::is_traced(state) && trace_fork) {
            int sig = SIGSTOP;
            siginfo_t info;
            memset(&info, 0, sizeof(siginfo_t));
            Ptrace::raise_stop(StopType::SignalDeliveryStop, sig, &info);
            if (sig != 0) {
                WARN("Fork SIGSTOP not skipped: %d", sig);
            }
        }
    } else {
        ThreadState::Set(state);
        if (ret < 0) {
            ERROR("clone (probably fork) failed with %d", errno);
        }
        result = ret; // This process just continues normally

        if (Ptrace::is_traced(state) && trace_fork) {
            int sig = SIGTRAP;
            siginfo_t info;
            memset(&info, 0, sizeof(siginfo_t));
            Ptrace::raise_stop(StopType::EventStop, sig, &info, PTRACE_EVENT_FORK, ret);
        }
    }

    return result;
}

static long VForkMe(CloneArgs& args) {
    // Thank you FEX
    // https://github.com/FEX-Emu/FEX/pull/2690
    int parent_pid = getpid();
    pid_t parent_tid = gettid();
    int pipes[2];
    ASSERT(pipe2(pipes, O_CLOEXEC) != -1);

    char* shared_rootfs = nullptr;
    if ((args.guest_flags & CLONE_FS) && !g_config.no_rootfs) {
        shared_rootfs = (char*)mmap(nullptr, PATH_MAX, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        ASSERT(shared_rootfs != MAP_FAILED);
    }

    ThreadState* state = ThreadState::Get();
    u64 parent_flags = state->ptrace_data.constants.flags;
    bool trace_vfork = parent_flags & PTRACE_O_TRACEVFORK;
    bool trace_vfork_done = parent_flags & PTRACE_O_TRACEVFORKDONE;

    // Similar to fork handler, we need to signal to the tracer that the child SIGSTOP is to be skipped
    state->ptrace_data.stop_info.in_clone = true;
    // We don't need to block signals here, as nothing in signal handlers will lock (won't run malloc or lock these)
    // when we aren't in JIT code
    g_process_globals.before_fork();
    long result = fork(); // calls jemalloc prefork/postfork itself
    if (result == 0) {
        g_process_globals.after_fork_child();
    } else {
        g_process_globals.after_fork_parent();
    }
    state->ptrace_data.stop_info.in_clone = false;
    ASSERT(result >= 0);

    if (result == 0) {
        // Close the read end of the pipe.
        // Keep the write end open so the parent can poll it.
        close(pipes[0]);
        int pid = getpid();
        SIGLOG("%d vforked to %d", parent_pid, pid);
        ThreadState* state = ThreadState::Get();
        state->thread_stats = nullptr;
        g_process_globals.initialize();
        state->thread_stats = g_process_globals.shm_manager.addThread(gettid());
        g_process_globals.states.push_back(state);
        g_process_globals.vfork_rootfs = shared_rootfs;
        state->ptrace_data.constants.parent_tid = parent_tid;
        if (!trace_vfork) {
            state->ptrace_data.constants.tracer_pid = 0;
            state->ptrace_data.constants.flags = 0;
        }

        // TODO: probably clean up states here, but it doesn't matter cus it gets execve'd anyway
        if (args.new_rsp) {
            state->ctx.gprs[X86_REF_RSP] = args.new_rsp;
        }

        if (args.guest_flags & CLONE_SETTLS) {
            WARN("vfork giving us new TLS?");
            state->SetTLS(args.new_tls);
        }

        // If this happens we'd need to refactor our fork() call above probably
        if (args.child_tid) {
            WARN("vfork giving us child tid?");
        }

        // Wait for pidfd_open to finish
        pollfd pollfd{};
        pollfd.fd = pipes[0];
        pollfd.events = POLLIN | POLLOUT | POLLRDHUP | POLLERR | POLLHUP | POLLNVAL;
        sigset_t mask{};
        sigfillset(&mask);
        while (ppoll(&pollfd, 1, nullptr, &mask) == -1 && errno == EINTR)
            ;

        if (Ptrace::is_traced(state) && trace_vfork) {
            int sig = SIGSTOP;
            siginfo_t info;
            memset(&info, 0, sizeof(siginfo_t));
            Ptrace::raise_stop(StopType::SignalDeliveryStop, sig, &info);
            if (sig != 0) {
                WARN("Vfork SIGSTOP not skipped: %d", sig);
            }
        }
    } else {
        int child_pid = result;
        if (Ptrace::is_traced(state) && trace_vfork) {
            int sig = SIGTRAP;
            siginfo_t info;
            memset(&info, 0, sizeof(siginfo_t));
            Ptrace::raise_stop(StopType::EventStop, sig, &info, PTRACE_EVENT_VFORK, child_pid);
        }

        if (args.guest_flags & CLONE_PIDFD) {
            ASSERT(!(args.guest_flags & CLONE_PARENT_SETTID));
            if (!args.parent_tid) {
                WARN("CLONE_PIDFD but no args.parent_tid?");
            } else {
                int fd = syscall(SYS_pidfd_open, child_pid, 0);
                ASSERT_MSG(fd >= 0, "fd returned from pidfd_open is bad: %d", fd);
                *args.parent_tid = fd;
            }
        }

        // Close the write end of the pipe.
        close(pipes[1]);

        pollfd pollfd{};
        pollfd.fd = pipes[0];
        pollfd.events = POLLIN | POLLOUT | POLLRDHUP | POLLERR | POLLHUP | POLLNVAL;

        // Mask all signals until the child process returns.
        sigset_t mask{};
        sigfillset(&mask);
        while (ppoll(&pollfd, 1, nullptr, &mask) == -1 && errno == EINTR)
            ;

        // Close the read end now.
        close(pipes[0]);

        // HACK: Chromium will vfork and change the rootfs. We don't CLONE_VM so g_config.rootfs won't be updated here
        // but also g_rootfs_fd wouldn't be updated because the clone happens without CLONE_FILES. For now, allow chroot
        // to propagate through vfork like this
        if (shared_rootfs) {
            if (shared_rootfs[0]) {
                Filesystem::SetRootfs(shared_rootfs);
            }
            ::munmap(shared_rootfs, PATH_MAX);
        }

        if (Ptrace::is_traced(state) && trace_vfork_done) {
            int sig = SIGTRAP;
            siginfo_t info;
            memset(&info, 0, sizeof(siginfo_t));
            Ptrace::raise_stop(StopType::EventStop, sig, &info, PTRACE_EVENT_VFORK_DONE, child_pid);
        }
    }

    return result;
}

long Threads::Clone(ThreadState* current_state, CloneArgs* args) {
    std::string sflags = flags_to_string(args->guest_flags);
    STRACE("clone({%s}, stack: %lx, parid: %p, ctid: %p, tls: %lx)", sflags.c_str(), args->new_rsp, args->parent_tid, args->child_tid, args->new_tls);

    bool clone_fs = args->guest_flags & CLONE_FS;
    bool clone_vm = args->guest_flags & CLONE_VM;
    if (g_is_single_thread && clone_vm) {
        // No longer single threaded, start emitting fences
        g_is_single_thread = false;
        Recompiler::invalidateRangeGlobal(0, UINT64_MAX & ~0xFFFull, "clone with CLONE_VM happened");
    }

    if (clone_fs && !clone_vm) {
        // This would be quite cursed, because we'd have to use IPC to communicate any FS changes to the processes
        // that share the FS info. Hopefully we won't reach this ever but add a warning here
        WARN("CLONE_FS encountered without CLONE_VM");
    }

    // This would copy the stack on the cloned child which would cause chaos
    if (args->new_rsp == 0 && clone_vm) {
        WARN("CLONE_VM with new_rsp == 0");
    }

    // Not very well tested flags, most programs don't use them, so print them every time for now
    u64 sus_flags = CLONE_UNTRACED | CLONE_NEWCGROUP | CLONE_NEWNS | CLONE_NEWNET | CLONE_NEWPID | CLONE_NEWUSER | CLONE_NEWUTS | CLONE_IO |
                    CLONE_NEWIPC | CLONE_PIDFD;
    if (args->guest_flags & sus_flags) {
        WARN("Clone with rare flags!!\nSP: %lx, TLS: %lx, Flags: %s", args->new_rsp, args->new_tls, sflags.c_str());
    }

    u64 allowed_flags = CLONE_VM | CLONE_THREAD | CLONE_DETACHED | CLONE_SYSVSEM | CLONE_CHILD_CLEARTID | CLONE_CHILD_SETTID | CLONE_SIGHAND |
                        CLONE_FILES | CLONE_FS | CLONE_IO | CLONE_SETTLS | CLONE_PARENT_SETTID | CLONE_VFORK | CLONE_UNTRACED | CLONE_NEWNS |
                        CLONE_NEWUSER | CLONE_NEWUTS | CLONE_NEWIPC | CLONE_NEWNET | CLONE_NEWPID | CLONE_PIDFD | CLONE_NEWCGROUP;
    if ((args->guest_flags & ~CSIGNAL) & ~allowed_flags) {
        ERROR("Unsupported flags %s", sflags.c_str());
        return -ENOSYS;
    }

    long result;

    if (args->guest_flags & CLONE_VFORK) {
        // 99% of the time you get these flags because that's what you get when you run the vfork() function
        // But it's of course possible to run clone() with more flags than that and CLONE_VFORK, but warn if that happens
        if (args->guest_flags != (CLONE_VM | CLONE_VFORK | SIGCLD)) {
            WARN("CLONE_VFORK with %s", flags_to_string(args->guest_flags).c_str());
        }

        result = VForkMe(*args);
    } else if (!clone_vm) {
        result = ForkMe(*args);
    } else {
        result = CloneMe(*args);
    }

    return result;
}

std::pair<u8*, size_t> Threads::AllocateStack(bool mode32, bool exec) {
    struct rlimit stack_limit = {0};
    if (getrlimit(RLIMIT_STACK, &stack_limit) == -1) {
        ERROR("Failed to get stack size limit");
    }

    u64 stack_size = stack_limit.rlim_cur;
    if (stack_size == RLIM_INFINITY) {
        stack_size = 8 * 1024 * 1024;
    }

    u64 max_stack_size = stack_limit.rlim_max;
    if (max_stack_size == RLIM_INFINITY) {
        max_stack_size = 16 * 1024 * 1024;
    }

    max_stack_size &= ~0xFFF; // Make sure we are aligned

    u64 stack_hint;
    if (mode32) {
        stack_hint = 0xBFFF'F000 - max_stack_size;
    } else {
        // Randomish hint. Needs to be below 0x3f'ffff'ffff however as that is the lowest possible
        // user-space virtual memory (the one in Kernel SV39).
        stack_hint = 0x2A'FFFF'F000 - max_stack_size;
    }

    u8* base;
    int attempts = 0;
    int max_attempts = 14;
    const int stack_protections = PROT_READ | PROT_WRITE | (exec ? PROT_EXEC : 0);

    while (true) {
        VERBOSE("Attempting to allocate stack on %p", (void*)stack_hint);
        base = (u8*)g_mapper->map(mode32, (void*)stack_hint, max_stack_size, PROT_NONE,
                                  MAP_PRIVATE | MAP_FIXED_NOREPLACE | MAP_ANONYMOUS | MAP_GROWSDOWN | MAP_NORESERVE, -1, 0);
        if (base != MAP_FAILED) {
            break;
        }

        stack_hint -= max_stack_size;

        if (attempts++ >= max_attempts) {
            ERROR("Failed to allocate stack, ran out of attempts");
        }
    }

    u8* stack_pointer = (u8*)g_mapper->map(mode32, base + max_stack_size - stack_size, stack_size, stack_protections,
                                           MAP_FIXED | MAP_PRIVATE | MAP_ANONYMOUS | MAP_GROWSDOWN, -1, 0);
    if (stack_pointer == MAP_FAILED) {
        ERROR("Failed to allocate stack");
    }

    if (mode32) {
        ASSERT((u64)stack_pointer < UINT32_MAX);
    }

    VERBOSE("Allocated stack at %p", base);
    stack_pointer += stack_size;
    VERBOSE("Stack pointer at %p", stack_pointer);

    SMCLOG("Allocated stack: %p-%p", stack_pointer, stack_pointer + max_stack_size);
    return {stack_pointer, max_stack_size};
}

void Threads::StartThread(ThreadState* state) {
    if (state->recompiler->getCodeCache().usesQSBR()) {
        QSBR::mark_online();
    }
    state->recompiler->enterDispatcher(state);
}

void Threads::ExitThread(void* host_stack, int status) {
#ifdef __riscv
    if (host_stack) {
        register u64 a0 asm("a0") = (u64)host_stack;
        register u64 a1 asm("a1") = host_stack_size;
        register u64 a2 asm("a2") = (u64)status;
        register u64 a7 asm("a7") = SYS_munmap;
        asm volatile(R"(
            ecall
            mv a0, a2
            li a7, %[sys_exit]
            ecall
        )"
                     : "+r"(a0), "+r"(a7)
                     : "r"(a1), "r"(a2), [sys_exit] "i"(SYS_exit)
                     : "memory");
    }
#endif
    syscall(SYS_exit, status);
    UNREACHABLE();
}

int Threads::Unshare(int flags) {
    WARN("unshare(%s)", flags_to_string(flags).c_str());
    return ::unshare(flags);
}
