set_xmakever("3.0.0")
set_project("tape-library")
set_version("0.1.0", {build = "%Y%m%d"})
set_languages("c++23")
set_encodings("utf-8")
set_warnings("all", "error")

-- The platforms with a passthrough channel behind tl::xfer::channel: SG_IO on
-- Linux, SPTI on Windows. Refuse to configure for any other.
set_allowedplats("linux", "windows", "mingw")

add_repositories("repo https://gitee.com/gycherish/xrepo.git")
add_requires("catch2", "argparse", "nlohmann_json")

add_rules("mode.debug", "mode.release")
add_includedirs("include")

-- std::print writes to a Windows console through __open_terminal /
-- __write_to_terminal, which libstdc++ keeps out of the main library and in
-- libstdc++exp.a. Without this every target that prints fails to link, and the
-- error names those two symbols rather than std::print.
if is_plat("mingw") then
    add_syslinks("stdc++exp")
end

-- The scanner finds tape drives and changers by enumerating device interfaces,
-- which is SetupAPI's job.
if is_plat("windows", "mingw") then
    add_syslinks("setupapi")
end

-- Link the mingw C/C++ runtime statically, so the tools run outside an msys2
-- shell instead of failing to start on a missing libstdc++/libgcc/libwinpthread.
if is_plat("mingw") then
    add_ldflags("-static", {force = true})
end

includes("src")
includes("tests")
includes("tools")
includes("doc")
