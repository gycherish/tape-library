set_xmakever("3.0.0")
set_project("tape-library")
set_version("0.1.0", {build = "%Y%m%d"})
set_languages("c++23")
set_encodings("utf-8")
set_warnings("all", "error")

-- Linux only for now: refuse to configure for any other platform.
set_allowedplats("linux")

add_repositories("repo https://gitee.com/gycherish/xrepo.git")
add_requires("catch2", "argparse", "nlohmann_json")

add_rules("mode.debug", "mode.release")
add_includedirs("include")

includes("src")
includes("tests")
includes("tools")
includes("doc")
