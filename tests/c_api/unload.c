/*
 * Auxid: The Rigid C++ Platform.
 *
 * Copyright (C) 2026 I-A-S (ias@iasoft.dev)
 * Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 * This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
 * Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.
 */

/* Loads the library, uses it on threads, and unloads it while they still run. They end after it is gone. */

#include <words.h>

#include <stdio.h>

#if defined(_WIN32)
#  include <windows.h>
typedef CRITICAL_SECTION Lock;
typedef CONDITION_VARIABLE Condition;
typedef HANDLE Thread;
#  define LOCK_INIT(lock, condition) (InitializeCriticalSection(lock), InitializeConditionVariable(condition))
#  define LOCK(lock) EnterCriticalSection(lock)
#  define UNLOCK(lock) LeaveCriticalSection(lock)
#  define WAIT(condition, lock) SleepConditionVariableCS(condition, lock, INFINITE)
#  define WAKE_ALL(condition) WakeAllConditionVariable(condition)
#  define THREAD_FUNCTION(name) DWORD WINAPI name(LPVOID unused)
#  define THREAD_RESULT ((void) unused, 0)
#  define START(thread, function) ((*(thread) = CreateThread(NULL, 0, function, NULL, 0, NULL)) != NULL)
#  define JOIN(thread) (WaitForSingleObject(thread, INFINITE), CloseHandle(thread))
#  define OPEN(path) ((void *) LoadLibraryA(path))
#  define FIND(library, name) ((void *) GetProcAddress((HMODULE) (library), name))
#  define CLOSE(library) FreeLibrary((HMODULE) (library))
#else
#  include <dlfcn.h>
#  include <pthread.h>
typedef pthread_mutex_t Lock;
typedef pthread_cond_t Condition;
typedef pthread_t Thread;
#  define LOCK_INIT(lock, condition) (pthread_mutex_init(lock, NULL), pthread_cond_init(condition, NULL))
#  define LOCK(lock) pthread_mutex_lock(lock)
#  define UNLOCK(lock) pthread_mutex_unlock(lock)
#  define WAIT(condition, lock) pthread_cond_wait(condition, lock)
#  define WAKE_ALL(condition) pthread_cond_broadcast(condition)
#  define THREAD_FUNCTION(name) void *name(void *unused)
#  define THREAD_RESULT unused
#  define START(thread, function) (pthread_create(thread, NULL, function, NULL) == 0)
#  define JOIN(thread) pthread_join(thread, NULL)
#  define OPEN(path) dlopen(path, RTLD_NOW | RTLD_LOCAL)
#  define FIND(library, name) dlsym(library, name)
#  define CLOSE(library) dlclose(library)
#endif

#define THREADS 8

typedef int32_t (*Create)(const WordsOptions *, Words **);
typedef int32_t (*Add)(Words *, const char *);
typedef void (*Destroy)(Words *);

static Create g_create;
static Add g_add;
static Destroy g_destroy;

static Lock g_mutex;
static Condition g_changed;
static int g_done = 0;
static int g_unloaded = 0;
static int g_failures = 0;

static THREAD_FUNCTION(work)
{
  Words *words = NULL;
  int i;
  int failed = g_create(NULL, &words) != 0;
  for (i = 0; !failed && i < 1000; ++i)
    failed = g_add(words, "word") != 0;
  g_destroy(words);

  LOCK(&g_mutex);
  g_failures += failed;
  ++g_done;
  WAKE_ALL(&g_changed);
  while (!g_unloaded)
    WAIT(&g_changed, &g_mutex);
  UNLOCK(&g_mutex);
  return THREAD_RESULT;
}

int main(int argc, char **argv)
{
  int round;
  LOCK_INIT(&g_mutex, &g_changed);
  for (round = 0; argc > 1 && round < 20; ++round)
  {
    Thread threads[THREADS];
    int i;
    void *library = OPEN(argv[1]);
    if (library == NULL)
    {
      printf("%s cannot be loaded\n", argv[1]);
      return 1;
    }
    *(void **) &g_create = FIND(library, "words_create");
    *(void **) &g_add = FIND(library, "words_add");
    *(void **) &g_destroy = FIND(library, "words_destroy");

    g_done = 0;
    g_unloaded = 0;
    for (i = 0; i < THREADS; ++i)
      if (!START(&threads[i], work))
        return 1;
    LOCK(&g_mutex);
    while (g_done < THREADS)
      WAIT(&g_changed, &g_mutex);
    CLOSE(library);
    g_unloaded = 1;
    WAKE_ALL(&g_changed);
    UNLOCK(&g_mutex);
    for (i = 0; i < THREADS; ++i)
      JOIN(threads[i]);
  }
  printf("%d failures, %d rounds\n", g_failures, round);
  return g_failures == 0 && round == 20 ? 0 : 1;
}
