"""Compile one small program per C++23 feature and report what a toolchain supports.

Example: python tools/probe_cxx23.py g++ -std=c++23
         python tools/probe_cxx23.py cl /std:c++latest /EHsc /Zc:__cplusplus /nologo
Exits with an error only when a feature marked as required does not work.
"""

from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

# Features the source relies on. Everything else needs a fallback or is not used.
REQUIRED = {"expected", "to_underlying", "string contains", "size_t literal"}

FEATURES = {
    "expected": "#include <expected>\nstd::expected<int,int> f(){return std::unexpected(1);}\n"
                "int main(){return f().transform([](int i){return i;}).value_or(0);}",
    "to_underlying": "#include <utility>\nenum class E{a};int main(){return std::to_underlying(E::a);}",
    "unreachable": "#include <utility>\nint main(int c,char**){if(c>0)return 0;std::unreachable();}",
    "byteswap": "#include <bit>\nstatic_assert(std::byteswap(0x0102u)==0x02010000u);int main(){}",
    "string contains": "#include <string_view>\nstatic_assert(std::string_view(\"ab\").contains('b'));int main(){}",
    "if consteval": "constexpr int f(){if consteval{return 0;}else{return 1;}}static_assert(f()==0);int main(){}",
    "deducing this": "struct S{int v=0;auto&& get(this auto&& self){return self.v;}};int main(){return S{}.get();}",
    "static call operator": "struct S{static int operator()(int i){return i;}};int main(){return S{}(0);}",
    "size_t literal": "int main(){return static_cast<int>(0uz);}",
    "assume": "int main(int c,char**){[[assume(c>=0)]];return 0;}",
    "multidimensional subscript": "struct S{int operator[](int a,int b)const{return a+b;}};int main(){return S{}[0,0];}",
    "ranges::to": "#include <ranges>\n#include <vector>\nint main(){auto v=std::views::iota(0,3)|std::ranges::to<std::vector>();"
                  "return static_cast<int>(v.size())-3;}",
    "views::zip": "#include <ranges>\n#include <vector>\nint main(){std::vector<int> a{0},b{0};"
                  "for(auto [x,y]:std::views::zip(a,b))return x+y;return 1;}",
    "views::enumerate": "#include <ranges>\n#include <vector>\nint main(){std::vector<int> a{0};"
                        "for(auto [i,x]:std::views::enumerate(a))return static_cast<int>(i)+x;return 1;}",
    "views::chunk_by": "#include <ranges>\n#include <vector>\n#include <functional>\nint main(){std::vector<int> a{1,1};"
                       "for(auto g:a|std::views::chunk_by(std::equal_to{}))return static_cast<int>(g.size())-2;return 1;}",
    "ranges::fold_left": "#include <algorithm>\n#include <functional>\n#include <vector>\nint main(){std::vector<int> a{0,0};"
                         "return std::ranges::fold_left(a,0,std::plus{});}",
    "print": "#include <print>\nint main(){std::println(\"{}\",1);}",
    "format": "#include <format>\nint main(){return static_cast<int>(std::format(\"{:02}\",1).size())-2;}",
    "out_ptr": "#include <memory>\nvoid f(int**p){*p=new int(0);}int main(){std::unique_ptr<int> p;f(std::out_ptr(p));return *p;}",
    "flat_map": "#include <flat_map>\nint main(){std::flat_map<int,int> m;m[1]=0;return m.at(1);}",
    "move_only_function": "#include <functional>\nint main(){std::move_only_function<int()> f=[]{return 0;};return f();}",
    "bind_back": "#include <functional>\nint main(){return std::bind_back([](int a,int b){return a+b;},0)(0);}",
    "generator": "#include <generator>\nstd::generator<int> g(){co_yield 0;}int main(){for(int i:g())return i;return 1;}",
    "mdspan": "#include <mdspan>\nint main(){int d[4]{};std::mdspan m(d,2,2);return m[1,1];}",
    "stacktrace": "#include <stacktrace>\nint main(){return std::stacktrace::current().empty()?1:0;}",
    "spanstream": "#include <spanstream>\nint main(){char b[4];std::ospanstream s(b);s<<1;return s?0:1;}",
    "start_lifetime_as": "#include <memory>\nint main(){alignas(int) char b[sizeof(int)]{};return *std::start_lifetime_as<int>(b);}",
    "jthread": "#include <thread>\nint main(){std::jthread t([](std::stop_token s){(void)s.stop_requested();});}",
    "module std": "import std;\nint main(){std::vector<int> v;return static_cast<int>(v.size());}",
}


def probe(command, name, folder):
    directory = Path(folder) / str(list(FEATURES).index(name))
    directory.mkdir()
    (directory / "probe.cpp").write_text(FEATURES[name] + "\n", encoding="utf-8")
    msvc = Path(command[0]).stem.lower() in ("cl", "clang-cl")
    program = directory / "probe.exe"
    # Some standard libraries need an extra library for these two.
    for extra in ([], ["-lstdc++exp"]) if not msvc else ([],):
        build = command + ["probe.cpp"] + ([f"/Fe:{program}"] if msvc else ["-o", str(program), *extra])
        built = subprocess.run(build, cwd=directory, capture_output=True, text=True, errors="replace")
        if built.returncode == 0:
            ran = subprocess.run([str(program)], cwd=directory, capture_output=True)
            return "yes" if ran.returncode == 0 else f"fails at run time ({ran.returncode})"
    return "no"


def main():
    command = [item for item in sys.argv[1:] if item != "--json"]
    if not command:
        sys.exit(__doc__)
    with tempfile.TemporaryDirectory() as folder, ThreadPoolExecutor(min(8, os.cpu_count() or 1)) as pool:
        results = dict(zip(FEATURES, pool.map(lambda name: probe(command, name, folder), FEATURES)))
    if "--json" in sys.argv:
        print(json.dumps(results, indent=2))
    else:
        for name, result in results.items():
            print(f"{name:28}{result}{'  (required)' if name in REQUIRED else ''}")
    missing = sorted(name for name in REQUIRED if results[name] != "yes")
    if missing:
        sys.exit("Required features are missing: " + ", ".join(missing))


if __name__ == "__main__":
    main()
