#include "../Source/ReaperRuntime.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>

int main (int argc, char** argv)
{
    assert (argc == 2);
    const std::filesystem::path sandbox (argv[1]);
    std::filesystem::create_directories (sandbox);
    const auto directory = ReaperRuntime::pathFromUtf8 ((sandbox / "账户 with spaces" / "nested" / "bridge").string());
    const std::string token (32, 'a');
    const auto path = ReaperRuntime::file (directory, token, true);
    ReaperRuntime::Status before;
    before.track = 1; before.project = 1; before.heartbeat = 40; before.db = -6;
    assert (ReaperRuntime::write (path, before));
    ReaperRuntime::Status result;
    assert (ReaperRuntime::read (path, result) && result.heartbeat == 40 && result.db == -6);
    auto after = before; after.heartbeat = 41; after.db = 0;
    assert (ReaperRuntime::write (path, after));
    assert (ReaperRuntime::read (path, result) && result.heartbeat == 41 && result.db == 0);
    assert (! std::filesystem::exists (path.string() + ".new"));

    // A blocked parent must fail without replacing another file or retaining
    // a partial .new record. A directory at the destination tests rename failure.
    const auto blocker = sandbox / "blocked parent";
    { std::ofstream stream (blocker); stream << "preserve"; }
    assert (! ReaperRuntime::write (ReaperRuntime::pathFromUtf8 ((blocker / "status").string()), before));
    { std::ifstream stream (blocker); std::string value; stream >> value; assert (value == "preserve"); }
    const auto blockedTarget = sandbox / "directory destination";
    std::filesystem::create_directories (blockedTarget / "keep");
    assert (! ReaperRuntime::write (ReaperRuntime::pathFromUtf8 (blockedTarget.string()), before));
    assert (std::filesystem::is_directory (blockedTarget / "keep"));
    assert (! std::filesystem::exists (blockedTarget.string() + ".new"));

    // Malformed/truncated/extra-byte records cannot publish partially read data.
    const auto retained = result.heartbeat;
    { std::ofstream stream (path.string(), std::ios::binary | std::ios::trunc); stream.put ('x'); }
    assert (! ReaperRuntime::read (path, result) && result.heartbeat == retained);
    assert (ReaperRuntime::write (path, after));
    { std::ofstream stream (path.string(), std::ios::binary | std::ios::app); stream.put ('x'); }
    assert (! ReaperRuntime::read (path, result) && result.heartbeat == retained);
    after.signature = 0;
    assert (ReaperRuntime::write (path, after));
    assert (! ReaperRuntime::read (path, result) && result.heartbeat == retained);
    assert (ReaperRuntime::file (directory, "../../foreign", true).empty());
    assert (ReaperRuntime::file ({}, token, true).empty());
    assert (! ReaperRuntime::write (ReaperRuntime::Path {}, before));
    assert (! ReaperRuntime::read (ReaperRuntime::Path {}, result));

    assert (ReaperRuntime::write (path, before));
    const auto request = ReaperRuntime::file (directory, token, false);
    ReaperRuntime::Request command; command.created = 1;
    assert (ReaperRuntime::write (request, command));
    { std::ofstream (path.string() + ".new") << "stale"; }
    { std::ofstream (request.string() + ".new") << "stale"; }
    const auto foreign = sandbox / "foreign";
    { std::ofstream (foreign) << "keep"; }
    ReaperRuntime::remove (directory, token);
    ReaperRuntime::remove (directory, token);
    for (const auto& record : { path.string(), request.string(), path.string() + ".new", request.string() + ".new" })
        assert (! std::filesystem::exists (record));
    assert (std::filesystem::exists (foreign));
    std::cout << "Runtime files: Unicode paths, replacement, invalid records, failures and scoped cleanup passed\n";
}
