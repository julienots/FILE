# Hosted Windows runners only provide GDI OpenGL 1.1. Supply software drivers
# just to this CTest process, including the game exported into player_test.
$ErrorActionPreference = 'Stop'
$work = Join-Path $env:RUNNER_TEMP 'agr-graphics'
New-Item -ItemType Directory -Path $work -Force | Out-Null

function Expand-VerifiedDriver([string] $uri, [string] $digest, [string] $file) {
    $archive = Join-Path $work $file
    Invoke-WebRequest -Uri $uri -OutFile $archive -MaximumRetryCount 2
    if ((Get-FileHash -Algorithm SHA256 $archive).Hash -ne $digest) {
        throw "Unexpected SHA256 for $file"
    }
    & 7z x $archive "-o$work" -y | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "Cannot extract $file" }
}

$mesa = 'https://github.com/pal1000/mesa-dist-win/releases/download/26.3.3/mesa3d-26.3.3-release-msvc.7z'
$loader = 'https://sdk.lunarg.com/sdk/download/1.4.309.0/windows/VulkanRT-1.4.309.0-Components.zip'
Expand-VerifiedDriver $mesa '13e1eac06eae95235d9fc539479e76249aae620073db2a9f3724c25a4d92f48c' 'mesa.7z'
Expand-VerifiedDriver $loader '7d969f4d7b44e387667d3148f61559497c22d50cbe3d50adc9e5409afbce2df1' 'vulkan.zip'

$bin = Join-Path $work 'x64'
$env:PATH = "$bin;$env:PATH"
$env:SDL_OPENGL_LIBRARY = Join-Path $bin 'opengl32.dll'
$env:SDL_EGL_LIBRARY = Join-Path $bin 'libEGL.dll'
$env:SDL_VULKAN_LIBRARY = Join-Path $work 'VulkanRT-1.4.309.0-Components\x64\vulkan-1.dll'
$env:VK_DRIVER_FILES = Join-Path $bin 'lvp_icd.x86_64.json'
$env:AGR_REQUIRE_GPU_TESTS = '1'
ctest --preset release
if ($LASTEXITCODE -ne 0) { throw "Windows CTest failed ($LASTEXITCODE)" }
