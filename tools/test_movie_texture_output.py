"""Movie output-buffer mode (runtime/hle/movie.c): SS's texture buffer (capacity = RGBA frame size, base -> the
NvnTexture wrapper) must render into the texture; a plain byte buffer must stay NV12 in host memory. Game-free."""
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent


def ffmpeg_flags():
    if shutil.which("pkg-config"):
        return subprocess.run(
            ["pkg-config", "--cflags", "--libs", "libavformat", "libavcodec", "libavutil", "libswscale"],
            capture_output=True, text=True, check=True,
        ).stdout.split()
    brew = shutil.which("brew")  # macOS CI: Homebrew's ffmpeg, pkg-config not required
    if brew:
        prefix = subprocess.run([brew, "--prefix", "ffmpeg"], capture_output=True, text=True, check=True).stdout.strip()
        return [f"-I{prefix}/include", f"-L{prefix}/lib", "-lavformat", "-lavcodec", "-lavutil", "-lswscale"]
    return None


def test_movie_texture_output():
    if not shutil.which("clang"):
        print("movie texture output: SKIP clang not found on PATH (MSYS2 UCRT64)")
        return
    libs = ffmpeg_flags()
    if libs is None:
        print("movie texture output: SKIP no pkg-config or Homebrew ffmpeg")
        return
    with tempfile.TemporaryDirectory() as directory:
        exe = Path(directory) / ("movie-texture-test.exe" if os.name == "nt" else "movie-texture-test")
        subprocess.run(
            shlex.split(os.environ.get("CC", "clang")) +
            ["-std=gnu17", "-I.", "-x", "c", "tools/test_movie_texture_output.c"] + libs +
            ["-lm", "-o", str(exe)],
            cwd=ROOT, check=True,
        )
        run = subprocess.run([str(exe)], capture_output=True, text=True)
        print(run.stderr + run.stdout, end="")
        assert run.returncode == 0 and "movie texture output: ok" in run.stdout


if __name__ == "__main__":
    test_movie_texture_output()
