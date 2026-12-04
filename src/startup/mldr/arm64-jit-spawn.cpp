/*
 This file is part of Darling.
 Licensed under GPLv3.
*/

#include "arm64-jit-internal.h"
#include <spawn.h>

namespace {
constexpr size_t darwin_path_max = 1024;

struct SpawnDescriptor {
    uint64_t attributes_size, attributes;
    uint64_t actions_size, actions;
    uint64_t extensions[12];
};

struct SpawnAttributes {
    uint16_t flags, padding;
    uint32_t defaults, mask;
    int32_t group;
    uint32_t architectures[4];
};

struct SpawnAction {
    int32_t type, fd;
    union {
        struct {
            int32_t flags;
            uint16_t mode;
            char path[darwin_path_max];
        } open;
        int32_t dup_fd;
        char path[darwin_path_max];
    };
};
static_assert(sizeof(SpawnAction) == 1040);

struct SpawnResources {
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attributes;
    bool have_actions = false;
    bool have_attributes = false;

    ~SpawnResources() {
        if (have_actions) posix_spawn_file_actions_destroy(&actions);
        if (have_attributes) posix_spawnattr_destroy(&attributes);
    }
};

int spawn_errno(int error) {
    switch (error) {
    case EAGAIN: return 35;
    case ENAMETOOLONG: return 63;
    case ENOSYS: return 78;
    case ENOTSUP: return 45;
    default: return error;
    }
}
} // namespace

int Arm64JitCallbacks::launch_guest_process(const uint64_t* args, bool replace) {
    auto* pid_output = guest_buffer(args[0], sizeof(int32_t));
    if (args[0] && !pid_output) return EFAULT;
    const auto path = guest_path(args[1]);
    if (!path) return EFAULT;

    auto read_array = [&](uint64_t base, std::vector<std::string>& out) {
        constexpr size_t size_limit = 2u << 20;
        if (!base) return EFAULT;
        size_t bytes = 0;
        for (size_t i = 0; i < size_limit / sizeof(uint64_t); ++i) {
            const auto* slot = guest_buffer(base + i * sizeof(uint64_t), sizeof(uint64_t));
            if (!slot) return EFAULT;
            uint64_t address;
            std::memcpy(&address, slot, sizeof(address));
            if (!address) return 0;
            auto& string = out.emplace_back();
            while (bytes++ < size_limit) {
                const auto* ch = host_pointer(address++);
                if (!ch) return EFAULT;
                if (!*ch) break;
                string.push_back(*ch);
            }
            if (bytes > size_limit) return E2BIG;
        }
        return E2BIG;
    };

    SpawnDescriptor desc{};
    if (args[2]) {
        const auto* input = guest_buffer(args[2], sizeof(desc));
        if (!input) return EFAULT;
        std::memcpy(&desc, input, sizeof(desc));
        for (const auto extension : desc.extensions)
            if (extension) return 45; // ENOTSUP
    }

    std::vector<std::string> argv, env;
    if (const int result = read_array(args[3], argv)) return result;
    if (args[4]) {
        if (const int result = read_array(args[4], env)) return result;
    }
    if (argv.empty()) argv.push_back(*path);

    SpawnResources resources;
    uint32_t architectures[4]{};
    if (desc.attributes) {
        if (desc.attributes_size < sizeof(SpawnAttributes)) return EINVAL;
        const auto* input = guest_buffer(desc.attributes, sizeof(SpawnAttributes));
        if (!input) return EFAULT;
        SpawnAttributes attributes;
        std::memcpy(&attributes, input, sizeof(attributes));
        std::copy_n(attributes.architectures, std::size(architectures), architectures);
        constexpr uint16_t supported_flags = 0x040f;
        if (attributes.flags & ~supported_flags) return 45;
        int result = posix_spawnattr_init(&resources.attributes);
        if (result) return spawn_errno(result);
        resources.have_attributes = true;
        short flags = 0;
        if (attributes.flags & 1) flags |= POSIX_SPAWN_RESETIDS;
        if (attributes.flags & 2) {
            flags |= POSIX_SPAWN_SETPGROUP;
            result = posix_spawnattr_setpgroup(&resources.attributes, attributes.group);
        }
        if (!result && (attributes.flags & 4)) {
            flags |= POSIX_SPAWN_SETSIGDEF;
            sigset_t defaults;
            sigemptyset(&defaults);
            apply_guest_signal_mask(defaults, attributes.defaults, false);
            result = posix_spawnattr_setsigdefault(&resources.attributes, &defaults);
        }
        if (!result && (attributes.flags & 8)) {
            flags |= POSIX_SPAWN_SETSIGMASK;
            sigset_t mask;
            sigemptyset(&mask);
            apply_guest_signal_mask(mask, attributes.mask, false);
            result = posix_spawnattr_setsigmask(&resources.attributes, &mask);
        }
        if (attributes.flags & 0x0400) flags |= POSIX_SPAWN_SETSID;
        if (!result) result = posix_spawnattr_setflags(&resources.attributes, flags);
        if (result) return spawn_errno(result);
    }

    if (desc.actions) {
        int32_t header[2];
        const auto* input = guest_buffer(desc.actions, sizeof(header));
        if (!input) return EFAULT;
        std::memcpy(header, input, sizeof(header));
        if (header[1] < 0 || header[1] > header[0] ||
            desc.actions_size < sizeof(header) ||
            static_cast<uint64_t>(header[1]) > (desc.actions_size - sizeof(header)) / sizeof(SpawnAction))
            return EINVAL;
        int result = posix_spawn_file_actions_init(&resources.actions);
        if (result) return spawn_errno(result);
        resources.have_actions = true;
        for (int32_t i = 0; i < header[1]; ++i) {
            const uint64_t address = desc.actions + sizeof(header) + uint64_t(i) * sizeof(SpawnAction);
            const auto* record = guest_buffer(address, sizeof(SpawnAction));
            if (!record) return EFAULT;
            SpawnAction action;
            std::memcpy(&action, record, sizeof(action));
            switch (action.type) {
            case 0: { // open
                if (!std::memchr(action.open.path, 0, sizeof(action.open.path))) return EINVAL;
                const auto target = guest_path(address + offsetof(SpawnAction, open.path));
                if (!target) return EFAULT;
                const int options = action.open.flags;
                constexpr int supported = O_ACCMODE | 0x4 | 0x8 | 0x200 | 0x400 | 0x800 | 0x1000000;
                if (options & ~supported) return 45;
                int flags = options & O_ACCMODE;
                if (options & 0x4) flags |= O_NONBLOCK;
                if (options & 0x8) flags |= O_APPEND;
                if (options & 0x200) flags |= O_CREAT;
                if (options & 0x400) flags |= O_TRUNC;
                if (options & 0x800) flags |= O_EXCL;
                if (options & 0x1000000) flags |= O_CLOEXEC;
                result = posix_spawn_file_actions_addopen(&resources.actions, action.fd,
                                                          target->c_str(), flags, action.open.mode);
                break;
            }
            case 1:
                result = posix_spawn_file_actions_addclose(&resources.actions, action.fd);
                break;
            case 2:
            case 3: // dup2, inherit (dup2 onto itself clears close-on-exec)
                result = posix_spawn_file_actions_adddup2(&resources.actions, action.fd,
                                                          action.type == 2 ? action.dup_fd : action.fd);
                break;
            case 5: { // chdir
                if (!std::memchr(action.path, 0, sizeof(action.path))) return EINVAL;
                const auto target = guest_path(address + offsetof(SpawnAction, path));
                if (!target) return EFAULT;
                result = posix_spawn_file_actions_addchdir_np(&resources.actions, target->c_str());
                break;
            }
            case 6:
                result = posix_spawn_file_actions_addfchdir_np(&resources.actions, action.fd);
                break;
            default:
                return 45;
            }
            if (result) return spawn_errno(result);
        }
    }

    uint32_t magic;
    const int executable = open(path->c_str(), O_RDONLY | O_CLOEXEC);
    if (executable < 0) return spawn_errno(errno);
    const auto bytes = read(executable, &magic, sizeof(magic));
    const int read_error = errno;
    close(executable);
    if (bytes < 0) return spawn_errno(read_error);
    if (bytes != sizeof(magic)) return ENOEXEC;

    std::string loader;
    switch (magic) {
    case 0xfeedface: case 0xfeedfacf: case 0xcefaedfe: case 0xcffaedfe:
    case 0xcafebabe: case 0xbebafeca: case 0xcafebabf: case 0xbfbafeca: {
        char buffer[4096]{};
        uint64_t length;
        if (dserver_rpc_mldr_path(buffer, sizeof(buffer), &length) < 0 ||
            !std::memchr(buffer, 0, sizeof(buffer))) return EIO;
        loader = buffer;
        argv.insert(argv.begin(), loader + "!" + *path);
        env.insert(env.begin(), "__mldr_sockpath=" + std::string(__dserver_socket_address_data.sun_path));
        if (replace && __dserver_process_lifetime_pipe_fd >= 0) {
            env.insert(env.begin(), "__mldr_lifetime_pipe=" +
                       std::to_string(__dserver_process_lifetime_pipe_fd));
        }
        if (architectures[0]) {
            char preferences[80];
            std::snprintf(preferences, sizeof(preferences), "__mldr_bprefs=%x,%x,%x,%x",
                          architectures[0], architectures[1], architectures[2], architectures[3]);
            env.insert(env.begin(), preferences);
        }
        break;
    }
    case 0x464c457f: // ELF
        break;
    default:
        return ENOEXEC;
    }

    std::vector<char*> host_argv, host_env;
    for (auto& value : argv) host_argv.push_back(value.data());
    for (auto& value : env) host_env.push_back(value.data());
    host_argv.push_back(nullptr);
    host_env.push_back(nullptr);
    const char* target = loader.empty() ? path->c_str() : loader.c_str();
    if (replace) {
        int notify[2];
        if (pipe2(notify, O_CLOEXEC) < 0) return spawn_errno(errno);
        const int check = dserver_rpc_checkout(notify[0], !loader.empty());
        close(notify[0]);
        if (check < 0) {
            close(notify[1]);
            return spawn_errno(-check);
        }
        execve(target, host_argv.data(), host_env.data());
        const int error = errno;
        const char failed = 1;
        (void)write(notify[1], &failed, sizeof(failed));
        close(notify[1]);
        return spawn_errno(error);
    }

    pid_t pid;
    const int result = posix_spawn(&pid, target,
        resources.have_actions ? &resources.actions : nullptr,
        resources.have_attributes ? &resources.attributes : nullptr, host_argv.data(), host_env.data());
    if (result) return spawn_errno(result);
    if (pid_output) {
        const int32_t guest_pid = pid;
        std::memcpy(pid_output, &guest_pid, sizeof(guest_pid));
    }
    return 0;
}
