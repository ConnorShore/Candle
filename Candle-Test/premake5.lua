project "Candle-Test"
   kind "ConsoleApp"
   language "C++"
   cppdialect "C++23"

   targetdir ("%{wks.location}/bin/" .. outputdir .. "/%{prj.name}")
   objdir ("%{wks.location}/bin/int/" .. outputdir .. "/%{prj.name}")
   debugdir "%{wks.location}"

   multiprocessorcompile "On"

   files
   {
      "src/**.h",
      "src/**.cpp"
   }

   includedirs
   {
      "src",
      "%{wks.location}/Candle/src",
      "%{wks.location}/Candle/vendor/glm",
      "%{wks.location}/Candle/vendor/SDL3/SDL3/include",
      "%{wks.location}/Candle/vendor/imgui/imgui",
      "%{wks.location}/Candle/vendor/imgui/imgui/backends",
      "%{wks.location}/Candle/vendor/tracy/tracy/public",
      "%{wks.location}/Candle/vendor/VMA/VMA/include",
      "%{wks.location}/Candle/vendor/stb/stb",
      "%{wks.location}/Candle/vendor/ktx/ktx/include",
      "%{wks.location}/Candle/vendor/rapidyaml/rapidyaml/src",
      "%{wks.location}/Candle/vendor/rapidyaml/rapidyaml/ext/c4core.src",
      "$(VULKAN_SDK)/Include",
   }

   links
   {
      "Candle",
   }

   -- getenv reads the CDL_TEST_* options; the CRT's _dupenv_s replacement buys nothing in a test runner.
   defines { "_CRT_SECURE_NO_WARNINGS" }

   -- Must match Candle's: ktx is a static lib, and vendor/stb compiles out stb_image's path-taking loaders.
   defines { "KHRONOS_STATIC", "STBI_NO_STDIO" }

   filter "system:windows"
      -- Required by the static SDL3 build; they belong on the final executable
      -- rather than inside SDL3.lib. Vulkan comes from the installed SDK.
      libdirs { "$(VULKAN_SDK)/Lib" }
      links
      {
         "user32", "gdi32", "winmm", "imm32", "ole32", "oleaut32",
         "version", "uuid", "advapi32", "setupapi", "shell32",
         "vulkan-1",
      }

   filter {}

   filter "configurations:Debug"
      defines { "CDL_DEBUG" }
      symbols "On"

   filter "configurations:Release"
      defines { "CDL_RELEASE" }
      optimize "On"

   filter "configurations:Profile"
      defines { "CDL_PROFILE", "CDL_RELEASE" }
      optimize "On"
      symbols "On"

   filter "configurations:Dist"
      defines { "CDL_DIST" }
      runtime "Release"
      staticruntime "On"
      optimize "On"
      symbols "Off"

   filter {}
