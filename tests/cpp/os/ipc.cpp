// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// OS-CONTRACT conformance: auxid.ipc.

#include <auxid/macros.hpp>

#include <cstring>
#if !AU_PLATFORM_WINDOWS
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

import auxid;
import auxid.test;

using namespace au;

namespace
{
  [[nodiscard]] auto as_bytes(const char *text) -> Span<const u8>
  {
    // SAFETY: text is a literal, and any object may be read as bytes.
    AU_UNSAFE return Span<const u8>(reinterpret_cast<const u8 *>(text), std::strlen(text));
  }

  [[nodiscard]] auto as_text(Span<const u8> bytes) -> String
  {
    // SAFETY: chars and bytes have the same size and alignment, and String copies them.
    AU_UNSAFE return String(reinterpret_cast<const char *>(bytes.data()), bytes.size());
  }

  struct IpcBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "os::ipc";
    }

    auto declare_tests() -> void override
    {
#if defined(AU_PLATFORM_WASM)
      add_test("honest_absence", [this] { return honest_absence(); });
#else
      add_test("pipe_roundtrip_and_eof", [this] { return pipe_roundtrip_and_eof(); });
      add_test("channel_roundtrip", [this] { return channel_roundtrip(); });
      add_test("instance_lock", [this] { return instance_lock(); });
#  if !AU_PLATFORM_WINDOWS
      add_test("bind_keeps_unreachable_socket", [this] { return bind_keeps_unreachable_socket(); });
      add_test("socket_is_owner_only", [this] { return socket_is_owner_only(); });
      add_test("no_descriptor_is_inherited", [this] { return no_descriptor_is_inherited(); });
      add_test("no_access_is_not_held", [this] { return no_access_is_not_held(); });
#  endif
#endif
    }

#if defined(AU_PLATFORM_WASM)

    auto honest_absence() -> bool
    {
      // Contract: no processes in a wasm sandbox; every ipc op is an
      // honest Err.
      return check(ipc::pipe().is_err(), "pipe() is an honest Err on wasm") &&
             check(ipc::ChannelListener::bind("x").is_err(), "bind() is an honest Err on wasm") &&
             check(ipc::InstanceLock::acquire("x").is_err(), "acquire() is an honest Err on wasm");
    }

#else

#  if !AU_PLATFORM_WINDOWS
    [[nodiscard]] static auto node_path(const String &name, const char *suffix) -> String
    {
      String path = env::get_or("XDG_RUNTIME_DIR", "/tmp");
      path.append("/auxid.");
      path.append(name);
      // SAFETY: each caller passes a literal.
      AU_UNSAFE path.append(suffix);
      return path;
    }

    auto socket_is_owner_only() -> bool
    {
      const String name = String::format("test-mode-{}", time::monotonic_ns());
      auto listener = ipc::ChannelListener::bind(name);
      if (!check(listener.is_ok(), "bind ok"))
        return false;
      struct stat info{};
      return check(::stat(node_path(name, ".sock").c_str(), &info) == 0, "the node exists") &&
             check_eq(static_cast<int>(info.st_mode & 0777), 0600, "only the owner may connect");
    }

    [[nodiscard]] static auto inheritable_descriptors() -> int
    {
      int count = 0;
      for (int fd = 0; fd < 256; fd++)
      {
        const int flags = ::fcntl(fd, F_GETFD);
        if (flags >= 0 && (flags & FD_CLOEXEC) == 0)
          count++;
      }
      return count;
    }

    auto no_descriptor_is_inherited() -> bool
    {
      const int before = inheritable_descriptors();
      const String name = String::format("test-exec-{}", time::monotonic_ns());
      auto pair = ipc::pipe();
      auto listener = ipc::ChannelListener::bind(name);
      if (!check(pair.is_ok() && listener.is_ok(), "pipe and listener"))
        return false;
      auto client = ipc::Channel::connect(name);
      if (!check(client.is_ok(), "connected"))
        return false;
      auto server = listener.unwrap().accept();
      auto lock = ipc::InstanceLock::acquire(name);
      return check(server.is_ok() && lock.is_ok(), "accepted, and locked") &&
             check_eq(inheritable_descriptors(), before, "a child gets none of them");
    }

    auto no_access_is_not_held() -> bool
    {
      if (::geteuid() == 0)
        return true; // root may open everything
      const String key = String::format("test-noaccess-{}", time::monotonic_ns());
      const String path = node_path(key, ".lock");
      const int fd = ::open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0);
      if (!check(fd >= 0, "made a lock file without access"))
        return false;
      ::close(fd);
      auto lock = ipc::InstanceLock::acquire(key);
      const bool ok = check(lock.is_err(), "acquire is an Err") &&
                      check_not(ipc::is_already_held(lock.unwrap_err()), "but nobody holds the lock");
      ::unlink(path.c_str());
      return ok;
    }

    auto bind_keeps_unreachable_socket() -> bool
    {
      const String name = String::format("test-bind-{}", time::monotonic_ns());
      auto first = ipc::ChannelListener::bind(name);
      if (!check(first.is_ok(), "first bind ok"))
        return false;

      // A probe fails with EACCES, not ECONNREFUSED (as root it succeeds): the owner is alive either way.
      String path = env::get_or("XDG_RUNTIME_DIR", "/tmp");
      path.append("/auxid.");
      path.append(name);
      path.append(".sock");
      ::chmod(path.c_str(), 0);
      auto second = ipc::ChannelListener::bind(name);
      if (!check(second.is_err(), "second bind is an Err"))
        return false;

      ::chmod(path.c_str(), 0600);
      return check(ipc::Channel::connect(name).is_ok(), "the first listener is still reachable");
    }
#  endif

    auto pipe_roundtrip_and_eof() -> bool
    {
      auto pair = ipc::pipe();
      if (!check(pair.is_ok(), "pipe created"))
        return false;
      auto [reader, writer] = std::move(pair.unwrap());

      if (!check(writer.write_all(as_bytes("hello-pipe")).is_ok(), "write_all ok"))
        return false;

      u8 buffer[64] = {};
      auto got = reader.read(Span<u8>(buffer));
      if (!check(got.is_ok(), "read ok"))
        return false;
      if (!check_eq(as_text(Span<const u8>(buffer).first(got.unwrap())), "hello-pipe", "payload round-trips"))
        return false;

      writer.close();
      auto eof = reader.read(Span<u8>(buffer));
      return check(eof.is_ok(), "read after writer close is Ok") &&
             check_eq(eof.unwrap(), usize{0}, "Ok(0) = end of stream (contract)");
    }

    auto channel_roundtrip() -> bool
    {
      const String name = String::format("test-chan-{}", time::monotonic_ns());

      auto listener_res = ipc::ChannelListener::bind(StringView(name));
      if (!check(listener_res.is_ok(), "listener bound"))
        return false;
      auto listener = std::move(listener_res.unwrap());

      bool client_ok = false;
      auto client_res = Thread::create([&name, &client_ok] {
        auto chan_res = ipc::Channel::connect(StringView(name));
        if (chan_res.is_err())
          return;
        auto chan = std::move(chan_res.unwrap());
        if (chan.write_all(as_bytes("ping")).is_err())
          return;
        u8 buffer[16] = {};
        auto got = chan.read(Span<u8>(buffer));
        client_ok = got.is_ok() && as_text(Span<const u8>(buffer).first(got.unwrap())) == "pong";
      });
      if (!check(client_res.is_ok(), "client thread spawned"))
        return false;
      Thread client = std::move(client_res.unwrap());

      auto server_res = listener.accept();
      if (!check(server_res.is_ok(), "accept ok"))
      {
        client.join();
        return false;
      }
      auto server = std::move(server_res.unwrap());

      u8 buffer[16] = {};
      auto got = server.read(Span<u8>(buffer));
      const bool got_ping = got.is_ok() && as_text(Span<const u8>(buffer).first(got.unwrap())) == "ping";
      const bool sent_pong = server.write_all(as_bytes("pong")).is_ok();

      client.join();

      return check(got_ping, "server received ping") && check(sent_pong, "server sent pong") &&
             check(client_ok, "client received pong");
    }

    auto instance_lock() -> bool
    {
      const String key = String::format("test-lock-{}", time::monotonic_ns());
      const StringView key_view(key);

      auto first = ipc::InstanceLock::acquire(key_view);
      if (!check(first.is_ok(), "first acquire ok"))
        return false;

      auto second = ipc::InstanceLock::acquire(key_view);
      if (!check(second.is_err(), "second acquire fails while held"))
        return false;
      if (!check(ipc::is_already_held(second.unwrap_err()), "classifier: is_already_held"))
        return false;

      first.unwrap().release();
      auto third = ipc::InstanceLock::acquire(key_view);
      return check(third.is_ok(), "re-acquire after release ok");
    }

#endif
  };

  const test::AutoRegister<IpcBlock> _registered;
} // namespace
