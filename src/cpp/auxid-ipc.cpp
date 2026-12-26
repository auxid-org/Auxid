// auxid: trust-level 1
// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

module;

#include <auxid/macros.hpp>
#include <auxid_win32.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <utility>

#if !AU_PLATFORM_WINDOWS
#  include <fcntl.h>
#  include <sys/file.h>
#  include <sys/socket.h>
#  include <sys/stat.h>
#  include <sys/un.h>
#  include <unistd.h>
#endif

module auxid.ipc;

import auxid.memory;
import auxid.containers;

namespace au::ipc
{
  namespace
  {
#if defined(AU_PLATFORM_WASM)

    [[nodiscard]] auto wasm_absent(AU_NULL_TERMINATED const char *op) -> Error
    {
      // Honest absence (contract): no processes, no cross-process IPC.
      return Error(String::format("{}: not expressible in a wasm sandbox", op));
    }

#elif AU_PLATFORM_WINDOWS

    [[nodiscard]] auto to_handle(i64 native) noexcept -> void *
    {
      // SAFETY: a HANDLE stored as an integer; it is only passed back to the OS.
      AU_UNSAFE return reinterpret_cast<void *>(static_cast<std::intptr_t>(native));
    }

    [[nodiscard]] auto from_handle(void *handle) noexcept -> i64
    {
      // SAFETY: a HANDLE fits in 64 bits; to_handle reverses this.
      AU_UNSAFE return static_cast<i64>(reinterpret_cast<std::intptr_t>(handle));
    }

    [[nodiscard]] auto widen(StringView utf8) -> Vec<wchar_t>
    {
      if (utf8.size() > win32::MAX_TEXT_)
        panic("text of more than 2 GB passed to the OS");
      Vec<wchar_t> wide;
      if (!utf8.empty())
      {
        // SAFETY: reads utf8.size() bytes and only counts.
        AU_UNSAFE const int needed =
            ::MultiByteToWideChar(win32::CP_UTF8_, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
        if (needed > 0)
        {
          wide.resize(static_cast<usize>(needed));
          // SAFETY: the same input, written to the `needed` units just allocated.
          AU_UNSAFE ::MultiByteToWideChar(win32::CP_UTF8_, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(),
                                          needed);
        }
      }
      wide.push_back(L'\0');
      return wide;
    }

    // Contract realization: \\.\pipe\auxid.<name>
    [[nodiscard]] auto pipe_name_utf8(StringView name) -> String
    {
      String full("\\\\.\\pipe\\auxid.");
      full.append(name);
      return full;
    }

    [[nodiscard]] auto create_listener_instance(StringView name) -> Result<void *>
    {
      const String full = pipe_name_utf8(name);
      const Vec<wchar_t> wfull = widen(StringView(full));
      // SAFETY: widen null-terminates, and the name outlives the call.
      AU_UNSAFE void *handle =
          ::CreateNamedPipeW(wfull.data(), win32::PIPE_ACCESS_DUPLEX_, win32::PIPE_TYPE_BYTE_STREAM_,
                             win32::PIPE_UNLIMITED_INSTANCES_, 64 * 1024, 64 * 1024, 0, nullptr);
      if (handle == win32::invalid_handle())
        return fail(Error::os_last().ctx("ipc::ChannelListener::bind"));
      // SAFETY: the caller owns the handle. It has nothing of the name.
      AU_UNSAFE return handle;
    }

    [[nodiscard]] auto read_handle(i64 native, Span<u8> buffer, AU_NULL_TERMINATED const char *op) -> Result<usize>
    {
      // A short read is allowed; a size cut to 32 bits could become 0, which reads as end of stream.
      const unsigned long want =
          buffer.size() < win32::MAX_TEXT_ ? static_cast<unsigned long>(buffer.size()) : win32::MAX_TEXT_;
      unsigned long got = 0;
      // SAFETY: writes at most buffer.size() bytes into buffer, and the count into got.
      AU_UNSAFE const int ok = ::ReadFile(to_handle(native), buffer.data(), want, &got, nullptr);
      if (ok == 0)
      {
        Error err = Error::os_last();
        if (static_cast<unsigned long>(err.code) == win32::ERROR_BROKEN_PIPE_)
          return usize{0}; // peer/writer closed = end of stream
        return fail(std::move(err).ctx(op));
      }
      return static_cast<usize>(got);
    }

    [[nodiscard]] auto write_handle(i64 native, Span<const u8> data, AU_NULL_TERMINATED const char *op) -> Result<usize>
    {
      const unsigned long want =
          data.size() < win32::MAX_TEXT_ ? static_cast<unsigned long>(data.size()) : win32::MAX_TEXT_;
      unsigned long put = 0;
      // SAFETY: reads at most data.size() bytes of data, and writes the count into put.
      AU_UNSAFE const int ok = ::WriteFile(to_handle(native), data.data(), want, &put, nullptr);
      if (ok == 0)
        return fail(Error::os_last().ctx(op));
      return static_cast<usize>(put);
    }

    auto close_handle(i64 &native) -> void
    {
      if (native != K_INVALID_IPC_HANDLE)
      {
        // SAFETY: native is an open handle this object owns; it is cleared below, so it is closed once.
        AU_UNSAFE ::CloseHandle(to_handle(native));
        native = K_INVALID_IPC_HANDLE;
      }
    }

#else // POSIX

    // Contract realization: <XDG_RUNTIME_DIR|/tmp>/auxid.<name>.sock|.lock
    [[nodiscard]] auto runtime_path(StringView name, AU_NULL_TERMINATED const char *suffix) -> String
    {
      // SAFETY: the value is copied before anything here can change it; a set() on another thread at the same time
      // is the caller's error (docs/OS-CONTRACT.md).
      AU_UNSAFE const char *base = ::getenv("XDG_RUNTIME_DIR");
      // SAFETY: getenv returns null or null-terminated text.
      AU_UNSAFE String path(base != nullptr ? base : "/tmp");
      path.append("/auxid.");
      path.append(name);
      path.append(suffix);
      return path;
    }

    [[nodiscard]] auto last_errno() noexcept -> int
    {
      // SAFETY: errno is this thread's own.
      AU_UNSAFE return errno;
    }

    auto close_raw(int fd) noexcept -> void
    {
      // SAFETY: each caller owns fd, an open descriptor, and does not use it again.
      AU_UNSAFE ::close(fd);
    }

    // Every descriptor made here is close-on-exec, so that a child process does not get a copy by accident.
#  if !defined(AU_PLATFORM_LINUX)
    // Without pipe2 and accept4, a child that another thread starts between the two calls still gets a copy.
    [[nodiscard]] auto set_cloexec(int fd) noexcept -> bool
    {
      // SAFETY: takes and returns only integers.
      AU_UNSAFE return ::fcntl(fd, F_SETFD, FD_CLOEXEC) == 0;
    }

    // fd, or -1 with errno set and fd closed.
    [[nodiscard]] auto cloexec_or_close(int fd) noexcept -> int
    {
      if (fd < 0 || set_cloexec(fd))
        return fd;
      const int saved = last_errno();
      close_raw(fd);
      // SAFETY: errno is this thread's own.
      AU_UNSAFE errno = saved;
      return -1;
    }
#  endif

    // A new Unix socket, or -1 with errno set.
    [[nodiscard]] auto unix_socket() noexcept -> int
    {
#  if defined(AU_PLATFORM_LINUX)
      // SAFETY: takes and returns only integers.
      AU_UNSAFE return ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
#  else
      // SAFETY: takes and returns only integers.
      AU_UNSAFE const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
      return cloexec_or_close(fd);
#  endif
    }

    // The next client of a listening socket, or -1 with errno set.
    [[nodiscard]] auto accept_client(int listener) noexcept -> int
    {
#  if defined(AU_PLATFORM_LINUX)
      // SAFETY: null address and length ask for no address.
      AU_UNSAFE return ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
#  else
      // SAFETY: null address and length ask for no address.
      AU_UNSAFE const int fd = ::accept(listener, nullptr, nullptr);
      return cloexec_or_close(fd);
#  endif
    }

    auto set_nosigpipe(int fd) -> void
    {
#  if defined(SO_NOSIGPIPE)
      int one = 1;
      // SAFETY: reads sizeof(one) bytes of one.
      AU_UNSAFE ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#  else
      AU_UNUSED(fd);
#  endif
    }

    [[nodiscard]] auto fits_sockaddr(const String &path) -> bool
    {
      return path.size() + 1 <= sizeof(sockaddr_un::sun_path);
    }

    // SAFETY: all zeros is a valid sockaddr_un. The caller checked fits_sockaddr, so path fits with its terminator.
    AU_UNSAFE [[nodiscard]] auto sockaddr_of(const String &path) -> sockaddr_un
    {
      sockaddr_un addr{};
      addr.sun_family = AF_UNIX;
      std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
      return addr;
    }

    // SAFETY: the socket API takes every address as a sockaddr and goes by the family and size.
    AU_UNSAFE [[nodiscard]] auto connect_to(int fd, const String &path) -> bool
    {
      const sockaddr_un addr = sockaddr_of(path);
      return ::connect(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof(addr)) == 0;
    }

    // SAFETY: as for connect_to. The path is null-terminated.
    AU_UNSAFE [[nodiscard]] auto listen_on(int fd, const String &path) -> bool
    {
      const sockaddr_un addr = sockaddr_of(path);
      if (::bind(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof(addr)) != 0)
        return false;
      // Owner-only before listen(): until then, nobody can connect.
      if (::chmod(path.c_str(), 0600) == 0 && ::listen(fd, 8) == 0)
        return true;
      const int saved = errno;
      ::unlink(path.c_str());
      errno = saved;
      return false;
    }

    [[nodiscard]] auto read_fd(i64 native, Span<u8> buffer, AU_NULL_TERMINATED const char *op) -> Result<usize>
    {
      for (;;)
      {
        // SAFETY: writes at most buffer.size() bytes into buffer.
        AU_UNSAFE const auto got = ::read(static_cast<int>(native), buffer.data(), buffer.size());
        if (got >= 0)
          return static_cast<usize>(got); // 0 = end of stream
        if (last_errno() == EINTR)
          continue;
        return fail(Error::os_last().ctx(op));
      }
    }

    [[nodiscard]] auto write_fd(i64 native, Span<const u8> data, bool is_socket, AU_NULL_TERMINATED const char *op)
        -> Result<usize>
    {
      for (;;)
      {
#  if defined(MSG_NOSIGNAL)
        // SAFETY: reads at most data.size() bytes of data.
        AU_UNSAFE const auto put = is_socket ? ::send(static_cast<int>(native), data.data(), data.size(), MSG_NOSIGNAL)
                                             : ::write(static_cast<int>(native), data.data(), data.size());
#  else
        AU_UNUSED(is_socket); // SO_NOSIGPIPE was set at socket creation
        // SAFETY: reads at most data.size() bytes of data.
        AU_UNSAFE const auto put = ::write(static_cast<int>(native), data.data(), data.size());
#  endif
        if (put >= 0)
          return static_cast<usize>(put);
        if (last_errno() == EINTR)
          continue;
        return fail(Error::os_last().ctx(op));
      }
    }

    auto close_fd(i64 &native) -> void
    {
      if (native != K_INVALID_IPC_HANDLE)
      {
        close_raw(static_cast<int>(native));
        native = K_INVALID_IPC_HANDLE;
      }
    }

#endif
  } // namespace

#if defined(AU_PLATFORM_WASM)

  AUXID_API auto pipe() -> Result<PipePair>
  {
    return fail(wasm_absent("ipc::pipe"));
  }

  AUXID_API auto PipeReader::read(Span<u8>) -> Result<usize>
  {
    return fail(wasm_absent("ipc::PipeReader::read"));
  }

  AUXID_API auto PipeReader::close() -> void
  {
    m_native = K_INVALID_IPC_HANDLE;
  }

  AUXID_API auto PipeWriter::write(Span<const u8>) -> Result<usize>
  {
    return fail(wasm_absent("ipc::PipeWriter::write"));
  }

  AUXID_API auto PipeWriter::close() -> void
  {
    m_native = K_INVALID_IPC_HANDLE;
  }

  AUXID_API auto Channel::connect(StringView) -> Result<Channel>
  {
    return fail(wasm_absent("ipc::Channel::connect"));
  }

  AUXID_API auto Channel::read(Span<u8>) -> Result<usize>
  {
    return fail(wasm_absent("ipc::Channel::read"));
  }

  AUXID_API auto Channel::write(Span<const u8>) -> Result<usize>
  {
    return fail(wasm_absent("ipc::Channel::write"));
  }

  AUXID_API auto Channel::close() -> void
  {
    m_native = K_INVALID_IPC_HANDLE;
  }

  AUXID_API auto ChannelListener::bind(StringView) -> Result<ChannelListener>
  {
    return fail(wasm_absent("ipc::ChannelListener::bind"));
  }

  AUXID_API auto ChannelListener::accept() -> Result<Channel>
  {
    return fail(wasm_absent("ipc::ChannelListener::accept"));
  }

  AUXID_API auto ChannelListener::close() -> void
  {
    m_native = K_INVALID_IPC_HANDLE;
  }

  AUXID_API auto InstanceLock::acquire(StringView) -> Result<InstanceLock>
  {
    return fail(wasm_absent("ipc::InstanceLock::acquire"));
  }

  AUXID_API auto InstanceLock::release() -> void
  {
    m_native = K_INVALID_IPC_HANDLE;
  }

  AUXID_API auto is_closed(const Error &) noexcept -> bool
  {
    return false;
  }

  AUXID_API auto is_already_held(const Error &) noexcept -> bool
  {
    return false;
  }

#elif AU_PLATFORM_WINDOWS

  AUXID_API auto pipe() -> Result<PipePair>
  {
    void *read_end = nullptr;
    void *write_end = nullptr;
    // SAFETY: writes the two handles; null security and size 0 mean the defaults.
    AU_UNSAFE const int ok = ::CreatePipe(&read_end, &write_end, nullptr, 0);
    if (ok == 0)
      return fail(Error::os_last().ctx("ipc::pipe"));
    // SAFETY: both ends are new, and have no other owner.
    AU_UNSAFE return PipePair{PipeReader::adopt_native(from_handle(read_end)),
                              PipeWriter::adopt_native(from_handle(write_end))};
  }

  AUXID_API auto PipeReader::read(Span<u8> buffer) -> Result<usize>
  {
    return read_handle(m_native, buffer, "ipc::PipeReader::read");
  }

  AUXID_API auto PipeReader::close() -> void
  {
    close_handle(m_native);
  }

  AUXID_API auto PipeWriter::write(Span<const u8> data) -> Result<usize>
  {
    return write_handle(m_native, data, "ipc::PipeWriter::write");
  }

  AUXID_API auto PipeWriter::close() -> void
  {
    close_handle(m_native);
  }

  AUXID_API auto Channel::connect(StringView name) -> Result<Channel>
  {
    const String full = pipe_name_utf8(name);
    const Vec<wchar_t> wfull = widen(StringView(full));

    for (int attempt = 0; attempt < 8; attempt++)
    {
      // SAFETY: widen null-terminates, and the name outlives the call.
      AU_UNSAFE void *handle = ::CreateFileW(wfull.data(), win32::GENERIC_READ_ | win32::GENERIC_WRITE_, 0, nullptr,
                                             win32::OPEN_EXISTING_, 0, nullptr);
      if (handle != win32::invalid_handle())
        // SAFETY: just opened, and has no other owner.
        AU_UNSAFE return Channel::adopt_native(from_handle(handle));

      Error err = Error::os_last();
      if (static_cast<unsigned long>(err.code) != win32::ERROR_PIPE_BUSY_)
        return fail(std::move(err).ctx("ipc::Channel::connect"));
      // All instances busy: wait for the server to create a fresh one.
      // SAFETY: widen null-terminates, and the name outlives the call.
      AU_UNSAFE ::WaitNamedPipeW(wfull.data(), 2000);
    }
    return fail("ipc::Channel::connect: pipe stayed busy");
  }

  AUXID_API auto Channel::read(Span<u8> buffer) -> Result<usize>
  {
    return read_handle(m_native, buffer, "ipc::Channel::read");
  }

  AUXID_API auto Channel::write(Span<const u8> data) -> Result<usize>
  {
    return write_handle(m_native, data, "ipc::Channel::write");
  }

  AUXID_API auto Channel::close() -> void
  {
    close_handle(m_native);
  }

  AUXID_API auto ChannelListener::bind(StringView name) -> Result<ChannelListener>
  {
    auto instance = AU_TRY(create_listener_instance(name));
    ChannelListener listener;
    listener.m_native = from_handle(instance);
    listener.m_name = String(name);
    return listener;
  }

  AUXID_API auto ChannelListener::accept() -> Result<Channel>
  {
    if (m_native == K_INVALID_IPC_HANDLE)
      return fail("ipc::ChannelListener::accept: listener is closed");

    // SAFETY: m_native is an open pipe handle; a null overlapped means a blocking call.
    AU_UNSAFE const int ok = ::ConnectNamedPipe(to_handle(m_native), nullptr);
    if (ok == 0)
    {
      Error err = Error::os_last();
      // A client that connected between CreateNamedPipe and ConnectNamedPipe.
      if (static_cast<unsigned long>(err.code) != win32::ERROR_PIPE_CONNECTED_)
        return fail(std::move(err).ctx("ipc::ChannelListener::accept"));
    }

    const i64 connected = m_native;
    m_native = K_INVALID_IPC_HANDLE;

    // Stage the next instance before handing the connected one out.
    auto next = create_listener_instance(StringView(m_name));
    if (next.is_err())
    {
      // SAFETY: connected was taken out of m_native and has no other owner.
      AU_UNSAFE ::CloseHandle(to_handle(connected));
      return fail(std::move(next.unwrap_err()));
    }
    m_native = from_handle(next.unwrap());

    // SAFETY: m_native holds the next one now, so this has no other owner.
    AU_UNSAFE return Channel::adopt_native(connected);
  }

  AUXID_API auto ChannelListener::close() -> void
  {
    close_handle(m_native);
  }

  AUXID_API auto InstanceLock::acquire(StringView app_key) -> Result<InstanceLock>
  {
    String full("Local\\auxid.");
    full.append(app_key);
    const Vec<wchar_t> wfull = widen(StringView(full));

    // SAFETY: widen null-terminates, and the name outlives the call.
    AU_UNSAFE void *handle = ::CreateMutexW(nullptr, 1, wfull.data());
    if (handle == nullptr)
      return fail(Error::os_last().ctx("ipc::InstanceLock::acquire"));

    const Error last = Error::os_last();
    if (static_cast<unsigned long>(last.code) == win32::ERROR_ALREADY_EXISTS_)
    {
      // SAFETY: the handle was just opened and has no other owner.
      AU_UNSAFE ::CloseHandle(handle);
      return fail(Error(ErrorDomain::Os, last.code, String("ipc::InstanceLock::acquire: instance already held")));
    }

    InstanceLock lock;
    lock.m_native = from_handle(handle);
    return lock;
  }

  AUXID_API auto InstanceLock::release() -> void
  {
    close_handle(m_native);
  }

  AUXID_API auto is_closed(const Error &err) noexcept -> bool
  {
    if (err.domain != ErrorDomain::Os)
      return false;
    const auto code = static_cast<unsigned long>(err.code);
    return code == win32::ERROR_BROKEN_PIPE_ || code == win32::ERROR_NO_DATA_;
  }

  AUXID_API auto is_already_held(const Error &err) noexcept -> bool
  {
    return err.domain == ErrorDomain::Os && static_cast<unsigned long>(err.code) == win32::ERROR_ALREADY_EXISTS_;
  }

#else // POSIX

  AUXID_API auto pipe() -> Result<PipePair>
  {
    int fds[2] = {-1, -1};
#  if defined(AU_PLATFORM_LINUX)
    // SAFETY: writes the two descriptors into fds.
    AU_UNSAFE const int status = ::pipe2(fds, O_CLOEXEC);
#  else
    // SAFETY: writes the two descriptors into fds.
    AU_UNSAFE const int status = ::pipe(fds);
#  endif
    if (status != 0)
      return fail(Error::os_last().ctx("ipc::pipe"));
#  if !defined(AU_PLATFORM_LINUX)
    if (!set_cloexec(fds[0]) || !set_cloexec(fds[1]))
    {
      const int saved = last_errno();
      close_raw(fds[0]);
      close_raw(fds[1]);
      return fail(Error::os(saved).ctx("ipc::pipe"));
    }
#  endif
    // SAFETY: both ends are new, and have no other owner.
    AU_UNSAFE return PipePair{PipeReader::adopt_native(fds[0]), PipeWriter::adopt_native(fds[1])};
  }

  AUXID_API auto PipeReader::read(Span<u8> buffer) -> Result<usize>
  {
    return read_fd(m_native, buffer, "ipc::PipeReader::read");
  }

  AUXID_API auto PipeReader::close() -> void
  {
    close_fd(m_native);
  }

  AUXID_API auto PipeWriter::write(Span<const u8> data) -> Result<usize>
  {
    return write_fd(m_native, data, false, "ipc::PipeWriter::write");
  }

  AUXID_API auto PipeWriter::close() -> void
  {
    close_fd(m_native);
  }

  AUXID_API auto Channel::connect(StringView name) -> Result<Channel>
  {
    const String path = runtime_path(name, ".sock");
    if (!fits_sockaddr(path))
      return fail("ipc::Channel::connect: socket path too long");

    const int fd = unix_socket();
    if (fd < 0)
      return fail(Error::os_last().ctx("ipc::Channel::connect"));
    set_nosigpipe(fd);

    if (!connect_to(fd, path))
    {
      const int saved = last_errno();
      close_raw(fd);
      return fail(Error::os(saved).ctx("ipc::Channel::connect"));
    }
    // SAFETY: just opened, and has no other owner.
    AU_UNSAFE return Channel::adopt_native(fd);
  }

  AUXID_API auto Channel::read(Span<u8> buffer) -> Result<usize>
  {
    return read_fd(m_native, buffer, "ipc::Channel::read");
  }

  AUXID_API auto Channel::write(Span<const u8> data) -> Result<usize>
  {
    return write_fd(m_native, data, true, "ipc::Channel::write");
  }

  AUXID_API auto Channel::close() -> void
  {
    close_fd(m_native);
  }

  AUXID_API auto ChannelListener::bind(StringView name) -> Result<ChannelListener>
  {
    const String path = runtime_path(name, ".sock");
    if (!fits_sockaddr(path))
      return fail("ipc::ChannelListener::bind: socket path too long");

    // Stale-socket recovery (contract): probe; a refused connection means a
    // dead owner, so the stale node is unlinked before binding.
    {
      const int probe = unix_socket();
      if (probe >= 0)
      {
        if (connect_to(probe, path))
        {
          close_raw(probe);
          return fail(Error(ErrorDomain::Os, EADDRINUSE, String("ipc::ChannelListener::bind: name already in use")));
        }
        const int saved = last_errno();
        close_raw(probe);
        if (saved == ECONNREFUSED)
        {
          // SAFETY: path is null-terminated.
          AU_UNSAFE ::unlink(path.c_str());
        }
        else if (saved != ENOENT)
          return fail(Error::os(saved).ctx("ipc::ChannelListener::bind"));
      }
    }

    const int fd = unix_socket();
    if (fd < 0)
      return fail(Error::os_last().ctx("ipc::ChannelListener::bind"));
    set_nosigpipe(fd);

    if (!listen_on(fd, path))
    {
      const int saved = last_errno();
      close_raw(fd);
      return fail(Error::os(saved).ctx("ipc::ChannelListener::bind"));
    }

    ChannelListener listener;
    listener.m_native = fd;
    listener.m_name = path; // realized path, for unlink on close
    return listener;
  }

  AUXID_API auto ChannelListener::accept() -> Result<Channel>
  {
    if (m_native == K_INVALID_IPC_HANDLE)
      return fail("ipc::ChannelListener::accept: listener is closed");

    for (;;)
    {
      const int fd = accept_client(static_cast<int>(m_native));
      if (fd >= 0)
      {
        set_nosigpipe(fd);
        // SAFETY: just opened, and has no other owner.
        AU_UNSAFE return Channel::adopt_native(fd);
      }
      if (last_errno() == EINTR)
        continue;
      return fail(Error::os_last().ctx("ipc::ChannelListener::accept"));
    }
  }

  AUXID_API auto ChannelListener::close() -> void
  {
    if (m_native != K_INVALID_IPC_HANDLE && !m_name.empty())
    {
      // SAFETY: m_name is null-terminated.
      AU_UNSAFE ::unlink(m_name.c_str());
    }
    close_fd(m_native);
  }

  AUXID_API auto InstanceLock::acquire(StringView app_key) -> Result<InstanceLock>
  {
    const String path = runtime_path(app_key, ".lock");
    // SAFETY: path is null-terminated, and O_CREAT comes with the mode it requires.
    AU_UNSAFE const int fd = ::open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0)
      return fail(Error::os_last().ctx("ipc::InstanceLock::acquire"));

    // SAFETY: takes and returns only integers.
    AU_UNSAFE const int locked = ::flock(fd, LOCK_EX | LOCK_NB);
    if (locked != 0)
    {
      const int saved = last_errno();
      close_raw(fd);
      return fail(Error(ErrorDomain::Os, saved, String("ipc::InstanceLock::acquire: instance already held")));
    }

    // The lock file is deliberately never unlinked (unlink-vs-flock races);
    // the flock is released when the descriptor closes.
    InstanceLock lock;
    lock.m_native = fd;
    lock.m_path = path;
    return lock;
  }

  AUXID_API auto InstanceLock::release() -> void
  {
    close_fd(m_native);
  }

  AUXID_API auto is_closed(const Error &err) noexcept -> bool
  {
    return err.domain == ErrorDomain::Os && (err.code == EPIPE || err.code == ECONNRESET);
  }

  AUXID_API auto is_already_held(const Error &err) noexcept -> bool
  {
    return err.domain == ErrorDomain::Os && (err.code == EWOULDBLOCK || err.code == EAGAIN);
  }

#endif

  // Shared across platforms.

  AUXID_API auto PipeWriter::write_all(Span<const u8> data) -> Result<void>
  {
    usize done = 0;
    while (done < data.size())
    {
      auto put = AU_TRY(write(data.subspan(done)));
      if (put == 0)
        return fail("ipc::PipeWriter::write_all: zero-byte write");
      done += put;
    }
    return {};
  }

  AUXID_API auto Channel::write_all(Span<const u8> data) -> Result<void>
  {
    usize done = 0;
    while (done < data.size())
    {
      auto put = AU_TRY(write(data.subspan(done)));
      if (put == 0)
        return fail("ipc::Channel::write_all: zero-byte write");
      done += put;
    }
    return {};
  }
} // namespace au::ipc
