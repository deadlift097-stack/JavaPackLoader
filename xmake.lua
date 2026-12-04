add_rules("mode.debug", "mode.release")
set_policy("package.requires_lock", false)

package("preloader")
    set_homepage("https://github.com/LiteLDev/preloader-android")
    set_description("Preloader Android")
    add_urls("https://github.com/LiteLDev/preloader-android.git")
    add_versions("main", "main")
    add_deps("cmake")
    on_install("android", function (package)
        import("package.tools.cmake").install(package)
    end)
package_end()

add_requires("preloader")
add_requires("nlohmann_json v3.11.3")

target("JavaPackLoader")
    set_kind("shared")
    set_languages("c++20")
    set_strip("all")

    add_files(
        "src/main.cpp",
        "src/core/*.cpp",
        "src/atlas/*.cpp",
        "src/vfs/*.cpp",
        "src/layers/*.cpp",
        "src/ui/*.cpp"
    )
    add_includedirs("include", "src")
    add_packages("preloader", "nlohmann_json")

    if is_plat("android") then
        add_cxflags("-fPIC", "-O2", "-ffunction-sections", "-fdata-sections", "-fexceptions", "-w")
        add_cxxflags("-fno-rtti")
        add_shflags("-Wl,--gc-sections", "-Wl,--hash-style=gnu", "-Wl,-z,max-page-size=16384")
        add_links("android", "log", "z", "EGL", "GLESv3", "GLESv2")
    end

    after_build(function (target)
        if not target:is_plat("android") then return end
        import("lib.detect.find_tool")
        local python = find_tool("python3") or find_tool("python")
        assert(python, "Python 3 is required to package JavaPackLoader.levipack")
        os.vrunv(python.program, {
            path.join(os.projectdir(), "scripts", "package_levipack.py"),
            "--library", target:targetfile(),
            "--manifest", path.join(os.projectdir(), "manifest.json.in"),
            "--output", path.join(target:targetdir(), "JavaPackLoader.levipack")
        })
    end)
