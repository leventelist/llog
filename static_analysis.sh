#!/usr/bin/env bash
#
# Static code analysis for llog.
#
# Runs every analyzer that is installed and skips the rest:
#
#   gcc -fanalyzer   C sources, plus extra warnings   (always; needs gcc >= 10)
#   cppcheck         C sources                         (apt install cppcheck)
#   clang-tidy       C sources                         (apt install clang-tidy)
#   scan-build       C sources, clang static analyzer  (apt install clang-tools)
#   flawfinder       C sources, security patterns      (apt install flawfinder)
#   shellcheck       shell scripts                     (apt install shellcheck)
#   ruff / pyflakes  Python scripts                    (apt install ruff / pyflakes3)
#
# Usage: ./static_analysis.sh [-j N] [-o DIR] [-t tool,tool,...] [-s]
#   -j N   parallel jobs (default: nproc)
#   -o DIR report directory (default: build/analysis/reports)
#   -t     only run the listed tools (gcc,cppcheck,clang-tidy,scan-build,
#          flawfinder,shellcheck,python)
#   -s     strict: exit 1 if any tool reported findings
#
# Reports go to one file per tool in the report directory; a summary is
# printed at the end.

set -u -o pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ANALYSIS_DIR="$ROOT/build/analysis"
BUILD_DIR="$ANALYSIS_DIR/cmake"
REPORT_DIR="$ANALYSIS_DIR/reports"
JOBS="$(nproc 2>/dev/null || echo 4)"
ONLY=""
STRICT=0

while getopts "j:o:t:sh" opt; do
	case "$opt" in
	j) JOBS="$OPTARG" ;;
	o) REPORT_DIR="$(realpath -m "$OPTARG")" ;;
	t) ONLY=",$OPTARG," ;;
	s) STRICT=1 ;;
	h | *)
		sed -n '2,/^$/p' "$0" | sed 's/^# \{0,1\}//'
		exit 0
		;;
	esac
done

if [ -t 1 ]; then
	BOLD=$'\e[1m' RED=$'\e[31m' GREEN=$'\e[32m' YELLOW=$'\e[33m' RESET=$'\e[0m'
else
	BOLD="" RED="" GREEN="" YELLOW="" RESET=""
fi

declare -a SUMMARY=()
FOUND_ISSUES=0

want() { [ -z "$ONLY" ] || [[ "$ONLY" == *",$1,"* ]]; }
have() { command -v "$1" >/dev/null 2>&1; }
header() { printf '\n%s==> %s%s\n' "$BOLD" "$1" "$RESET"; }

# record <tool> <count> <report-file>
record() {
	local tool="$1" count="$2" file="$3"
	if [ "$count" -eq 0 ]; then
		SUMMARY+=("${GREEN}$(printf '%-12s' "$tool") clean${RESET}")
	else
		FOUND_ISSUES=1
		SUMMARY+=("${RED}$(printf '%-12s' "$tool") $count finding(s)${RESET}  -> ${file#"$ROOT"/}")
	fi
}

skip() {
	SUMMARY+=("${YELLOW}$(printf '%-12s' "$1") skipped ($2)${RESET}")
	printf '%sskipped: %s%s\n' "$YELLOW" "$2" "$RESET"
}

mkdir -p "$REPORT_DIR"

C_SOURCES=()
while IFS= read -r f; do C_SOURCES+=("$ROOT/$f"); done \
	< <(git -C "$ROOT" ls-files 'src/*.c')
SH_SOURCES=()
while IFS= read -r f; do SH_SOURCES+=("$ROOT/$f"); done \
	< <(git -C "$ROOT" ls-files '*.sh')
PY_SOURCES=()
while IFS= read -r f; do PY_SOURCES+=("$ROOT/$f"); done \
	< <(git -C "$ROOT" ls-files '*.py')

# ---------------------------------------------------------------------------
# Configure a separate CMake tree to get compile_commands.json (include paths,
# defines, generated llog_config.h). This never touches the normal build/ dir.
# ---------------------------------------------------------------------------
COMPILE_DB="$BUILD_DIR/compile_commands.json"
need_compile_db() {
	want gcc || want cppcheck || want clang-tidy || want scan-build
}
if need_compile_db; then
	header "Configuring CMake for analysis ($BUILD_DIR)"
	if ! cmake -S "$ROOT" -B "$BUILD_DIR" \
		-DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
		-DCMAKE_BUILD_TYPE=Debug >"$REPORT_DIR/cmake.log" 2>&1; then
		echo "${RED}CMake configure failed, see $REPORT_DIR/cmake.log${RESET}"
		cat "$REPORT_DIR/cmake.log"
		exit 2
	fi
	echo "ok"
fi

# Print "<file>\t<compile command without -o/-c>" per translation unit.
#
# compile_db_commands <logdir> <extra flags...>
# Prints one shell command per translation unit: the original gcc command from
# compile_commands.json with -o/-c dropped, extra flags appended, and stderr
# sent to <logdir>/NNNNN.log (so parallel jobs do not interleave output).
compile_db_commands() {
	python3 - "$COMPILE_DB" "$@" <<'EOF'
import json, shlex, sys
db, logdir, extra = sys.argv[1], sys.argv[2], sys.argv[3:]
for n, e in enumerate(json.load(open(db))):
    args = e.get("arguments") or shlex.split(e["command"])
    out, it = [], iter(args[1:])
    for a in it:
        if a == "-o":
            next(it, None)
        elif a != "-c" and a != e["file"]:
            out.append(a)
    cmd = shlex.join(["gcc", *out, *extra, "-c", e["file"], "-o", "/dev/null"])
    print(f"{cmd} 2>{shlex.quote(f'{logdir}/{n:05d}.log')}")
EOF
}

# ---------------------------------------------------------------------------
# GCC static analyzer + extra warnings
# ---------------------------------------------------------------------------
if want gcc; then
	header "gcc -fanalyzer"
	REPORT="$REPORT_DIR/gcc-analyzer.txt"
	if ! gcc -fanalyzer -x c -c /dev/null -o /dev/null 2>/dev/null; then
		skip gcc "gcc does not support -fanalyzer (need gcc >= 10)"
	else
		GCC_EXTRA=(
			-fanalyzer
			-fdiagnostics-plain-output
			-Wall -Wextra
			-Wformat=2 -Wformat-security -Wformat-truncation=2 -Wformat-overflow=2
			-Wshadow -Wcast-qual -Wpointer-arith -Wwrite-strings
			-Wstrict-prototypes -Wmissing-prototypes -Wold-style-definition
			-Wnull-dereference -Wduplicated-cond -Wduplicated-branches
			-Wlogical-op -Wjump-misses-init -Wdouble-promotion
			-Wstringop-overflow=4 -Wstringop-truncation -Warray-bounds=2
			-Wunused -Wundef -Wvla -Wimplicit-fallthrough
			-Wno-unused-parameter
			-O1 # some warnings (e.g. -Wnull-dereference) need optimization
		)
		LOG_DIR="$ANALYSIS_DIR/gcc-logs"
		mkdir -p "$LOG_DIR"
		find "$LOG_DIR" -maxdepth 1 -name '*.log' -delete
		compile_db_commands "$LOG_DIR" "${GCC_EXTRA[@]}" |
			xargs -P "$JOBS" -d '\n' -n 1 sh -c
		cat "$LOG_DIR"/*.log >"$REPORT" 2>/dev/null
		sed -i "s#$ROOT/##g" "$REPORT"
		COUNT=$(grep -cE '^[^ ]+:[0-9]+:[0-9]+: (warning|error):' "$REPORT" || true)
		grep -E '^[^ ]+:[0-9]+:[0-9]+: (warning|error):' "$REPORT" |
			sed -E 's/.*\[(-W[^]]+)\]$/\1/' | sort | uniq -c | sort -rn | head -20
		record gcc "$COUNT" "$REPORT"
	fi
fi

# ---------------------------------------------------------------------------
# cppcheck
# ---------------------------------------------------------------------------
if want cppcheck; then
	header "cppcheck"
	if ! have cppcheck; then
		skip cppcheck "not installed (apt install cppcheck)"
	else
		REPORT="$REPORT_DIR/cppcheck.txt"
		cppcheck --project="$COMPILE_DB" \
			--enable=warning,style,performance,portability \
			--inconclusive --inline-suppr \
			--suppress=missingIncludeSystem \
			--suppress='*:/usr/*' \
			--std=c11 -j "$JOBS" --quiet \
			--template='{file}:{line}:{column}: {severity}: {message} [{id}]' \
			2>"$REPORT" >/dev/null
		sed -i "s#$ROOT/##g" "$REPORT"
		COUNT=$(grep -cE '^[^ ]+:[0-9]+:[0-9]+: ' "$REPORT" || true)
		record cppcheck "$COUNT" "$REPORT"
	fi
fi

# ---------------------------------------------------------------------------
# clang-tidy
# ---------------------------------------------------------------------------
if want clang-tidy; then
	header "clang-tidy"
	if ! have clang-tidy; then
		skip clang-tidy "not installed (apt install clang-tidy)"
	else
		REPORT="$REPORT_DIR/clang-tidy.txt"
		CHECKS='-*,clang-analyzer-*,bugprone-*,cert-*,misc-*,performance-*,portability-*,readability-misleading-indentation,readability-non-const-parameter,-bugprone-easily-swappable-parameters,-misc-include-cleaner,-cert-err33-c,-bugprone-assignment-in-if-condition'
		printf '%s\n' "${C_SOURCES[@]}" |
			xargs -P "$JOBS" -n 1 clang-tidy -p "$BUILD_DIR" --quiet \
				--checks="$CHECKS" --header-filter="^$ROOT/src/.*" \
				2>/dev/null >"$REPORT"
		sed -i "s#$ROOT/##g" "$REPORT"
		COUNT=$(grep -cE '^[^ ]+:[0-9]+:[0-9]+: (warning|error):' "$REPORT" || true)
		record clang-tidy "$COUNT" "$REPORT"
	fi
fi

# ---------------------------------------------------------------------------
# scan-build (clang static analyzer, full build)
# ---------------------------------------------------------------------------
if want scan-build; then
	header "scan-build"
	if ! have scan-build; then
		skip scan-build "not installed (apt install clang-tools)"
	else
		REPORT="$REPORT_DIR/scan-build.txt"
		HTML_DIR="$REPORT_DIR/scan-build-html"
		SB_DIR="$ANALYSIS_DIR/scan-build-tree"
		rm -rf "${HTML_DIR:?}" "${SB_DIR:?}"
		scan-build cmake -S "$ROOT" -B "$SB_DIR" >/dev/null 2>&1
		scan-build -o "$HTML_DIR" --status-bugs \
			-enable-checker security.insecureAPI.strcpy \
			-enable-checker optin.portability.UnixAPI \
			make -C "$SB_DIR" -j "$JOBS" >"$REPORT" 2>&1
		COUNT=$(grep -oE 'scan-build: [0-9]+ bugs? found' "$REPORT" | grep -oE '[0-9]+' || echo 0)
		record scan-build "$COUNT" "$REPORT (HTML in ${HTML_DIR#"$ROOT"/})"
	fi
fi

# ---------------------------------------------------------------------------
# flawfinder
# ---------------------------------------------------------------------------
if want flawfinder; then
	header "flawfinder"
	if ! have flawfinder; then
		skip flawfinder "not installed (apt install flawfinder)"
	else
		REPORT="$REPORT_DIR/flawfinder.txt"
		flawfinder --minlevel=2 --columns --singleline --dataonly --quiet \
			"$ROOT/src" >"$REPORT" 2>&1
		sed -i "s#$ROOT/##g" "$REPORT"
		COUNT=$(grep -cE '^[^ ]+:[0-9]+:[0-9]+: ' "$REPORT" || true)
		record flawfinder "$COUNT" "$REPORT"
	fi
fi

# ---------------------------------------------------------------------------
# shellcheck
# ---------------------------------------------------------------------------
if want shellcheck; then
	header "shellcheck"
	if ! have shellcheck; then
		skip shellcheck "not installed (apt install shellcheck)"
	else
		REPORT="$REPORT_DIR/shellcheck.txt"
		shellcheck -f gcc "${SH_SOURCES[@]}" >"$REPORT" 2>&1
		sed -i "s#$ROOT/##g" "$REPORT"
		COUNT=$(grep -cE '^[^ ]+:[0-9]+:[0-9]+: ' "$REPORT" || true)
		record shellcheck "$COUNT" "$REPORT"
	fi
fi

# ---------------------------------------------------------------------------
# Python
# ---------------------------------------------------------------------------
if want python && [ "${#PY_SOURCES[@]}" -gt 0 ]; then
	header "python"
	REPORT="$REPORT_DIR/python.txt"
	if have ruff; then
		ruff check --no-cache --output-format=concise "${PY_SOURCES[@]}" >"$REPORT" 2>&1
		TOOL="python/ruff"
	elif have pyflakes3 || have pyflakes; then
		"$(command -v pyflakes3 || command -v pyflakes)" "${PY_SOURCES[@]}" >"$REPORT" 2>&1
		TOOL="python/pyflakes"
	else
		# Fallback: at least make sure everything compiles.
		python3 -c 'import ast, sys
for f in sys.argv[1:]: ast.parse(open(f).read(), f)' "${PY_SOURCES[@]}" >"$REPORT" 2>&1
		TOOL="python/compile"
		echo "(only syntax check; install ruff or pyflakes3 for more)"
	fi
	sed -i "s#$ROOT/##g" "$REPORT"
	COUNT=$(grep -cE '^[^ ]+:[0-9]+:([0-9]+:)? ' "$REPORT" || true)
	grep -q 'SyntaxError' "$REPORT" && COUNT=$((COUNT + 1))
	record "$TOOL" "$COUNT" "$REPORT"
fi

# ---------------------------------------------------------------------------
header "Summary"
for line in "${SUMMARY[@]}"; do printf '  %s\n' "$line"; done
printf '\nReports: %s\n' "${REPORT_DIR#"$ROOT"/}"

if [ "$STRICT" -eq 1 ] && [ "$FOUND_ISSUES" -eq 1 ]; then
	exit 1
fi
exit 0
