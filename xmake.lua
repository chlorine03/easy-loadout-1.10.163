set_xmakever("3.0.0")

includes("extern/CommonLibF4")

set_project("EasyLoadout")
set_version("1.0.0")
set_license("GPL-3.0-or-later")
set_languages("c++23")
set_arch("x64")
set_warnings("allextra")
set_encodings("utf-8")

add_rules("mode.debug", "mode.releasedbg")

target("EasyLoadout", function()
    add_rules("commonlibf4.plugin", {
        name = "EasyLoadout",
        author = "anthonycarter87-lgtm",
        description = "Save outfits and swap them with one press"
    })
    -- CI packages the DLL itself.
    set_values("commonlib.plugin.install", false)

    add_files("src/*.cpp")
    add_headerfiles("src/*.h")
    add_includedirs("src")
    set_pcxxheader("src/PCH.h")
    add_defines("NOMINMAX", "WIN32_LEAN_AND_MEAN")
end)

-- Outfit rules only; runs without the game.
target("OutfitTests", function()
    set_kind("binary")
    set_default(false)
    add_files("src/Outfit.cpp", "tests/OutfitTests.cpp")
    add_includedirs("src")
    add_tests("default")
end)
