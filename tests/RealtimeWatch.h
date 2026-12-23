#pragma once
// Replaces the heap and mutex functions of the whole program, so that calls made while
// `watching` is true on the current thread are counted. Include in ONE .cpp file of a test
// program. Linux with glibc only.
#include <dlfcn.h>
#include <pthread.h>

#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <mutex>
#include <new>

namespace
{
    thread_local bool watching = false;
    std::atomic<long> heapCalls { 0 }, lockCalls { 0 };
    void heapCall() noexcept { if (watching) ++heapCalls; }
}

extern "C"
{
    void* __libc_malloc (std::size_t);
    void* __libc_calloc (std::size_t, std::size_t);
    void* __libc_realloc (void*, std::size_t);
    void* __libc_memalign (std::size_t, std::size_t);
    void  __libc_free (void*);

    void* malloc (std::size_t n)                     { heapCall(); return __libc_malloc (n); }
    void* calloc (std::size_t a, std::size_t b)      { heapCall(); return __libc_calloc (a, b); }
    void* realloc (void* p, std::size_t n)           { heapCall(); return __libc_realloc (p, n); }
    void* aligned_alloc (std::size_t a, std::size_t n) { heapCall(); return __libc_memalign (a, n); }
    void* memalign (std::size_t a, std::size_t n)    { heapCall(); return __libc_memalign (a, n); }
    int   posix_memalign (void** out, std::size_t a, std::size_t n)
    {
        heapCall();
        *out = __libc_memalign (a, n);
        return *out == nullptr ? ENOMEM : 0;
    }
    void  free (void* p)                             { if (p != nullptr) heapCall(); __libc_free (p); }

    int pthread_mutex_lock (pthread_mutex_t* m)
    {
        using Fn = int (*) (pthread_mutex_t*);
        static Fn real = reinterpret_cast<Fn> (dlsym (RTLD_NEXT, "pthread_mutex_lock"));
        if (watching) ++lockCalls;
        return real (m);
    }
    int pthread_mutex_trylock (pthread_mutex_t* m)
    {
        using Fn = int (*) (pthread_mutex_t*);
        static Fn real = reinterpret_cast<Fn> (dlsym (RTLD_NEXT, "pthread_mutex_trylock"));
        if (watching) ++lockCalls;
        return real (m);
    }
}

void* operator new (std::size_t n)                  { heapCall(); if (void* p = __libc_malloc (n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[] (std::size_t n)                { return operator new (n); }
void  operator delete (void* p) noexcept            { if (p) heapCall(); __libc_free (p); }
void  operator delete[] (void* p) noexcept          { operator delete (p); }
void  operator delete (void* p, std::size_t) noexcept   { operator delete (p); }
void  operator delete[] (void* p, std::size_t) noexcept { operator delete (p); }

