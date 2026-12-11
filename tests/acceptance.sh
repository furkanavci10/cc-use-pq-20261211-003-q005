#!/bin/sh
set -eu
build=$1
secret_free_dir=$(mktemp -d /tmp/drainage-check.XXXXXX)
trap 'rm -f "$secret_free_dir/one" "$secret_free_dir/two" "$secret_free_dir/plan" "$secret_free_dir/compare" "$secret_free_dir/cups"; rmdir "$secret_free_dir"' EXIT HUP INT TERM
"$build/drainage" --check examples/commission.drain
"$build/drainage" --plan examples/commission.drain > "$secret_free_dir/plan"
"$build/drainage" examples/commission.drain > "$secret_free_dir/one"
"$build/drainage" examples/commission.drain > "$secret_free_dir/two"
cmp "$secret_free_dir/one" "$secret_free_dir/two"
"$build/drainage" --compare examples/commission.drain examples/commission.drain > "$secret_free_dir/compare"
awk -F, '
$1=="balance" { if ($3 < 12.499999 || $3 > 12.500001 || $6 < -1e-9 || $6 > 1e-9) exit 1; print; b=1 }
$1=="phase" { print; p+=1 }
$1=="site" { if ($8 == "unobserved") exit 1; print; s+=1 }
END { if (!(b && p==3 && s==3)) exit 1 }' "$secret_free_dir/one"
awk -F, '$1=="path" { print; p+=1 } END { if (p!=6) exit 1 }' "$secret_free_dir/plan"
awk -F, '$1=="outlet" { if ($5!=0 || $6!=0) exit 1; print; n+=1 } END { if (n!=2) exit 1 }' "$secret_free_dir/compare"
"$build/drainage" examples/cups.drain > "$secret_free_dir/cups"
awk -F, '
function near(a, b, tol) { d=a-b; return d >= -tol && d <= tol }
$1=="balance" { if (!near($2, 0, 3e-10) || !near($3, 0.3, 1e-9) || !near($4, 0.3, 1e-9) ||
                    !near($5, 0, 3e-10) || !near($6, 0, 3e-10)) exit 1; b=1 }
$1=="cup" { mass[$2]=$8; cs[$2]=$6; ce[$2]=$7; c+=1 }
END {
  if (!(b && c==11)) exit 1
  tol=3e-3
  split("a1 0.1 a2 0.2 b1 0.2 b2 0.1 wide 0.1 half1 0 half2 0.1 pre 0.1 post 0.1 none 0 whole 0.3", ref)
  for (i=1; i in ref; i+=2) { if (!near(mass[ref[i]], ref[i+1], tol)) exit 1 }
  if (mass["b1"]-mass["a1"] < 0.05) exit 1
  if (!near(mass["a1"]+mass["a2"], mass["whole"], 1e-12)) exit 1
  if (!near(mass["b1"]+mass["b2"], mass["whole"], 1e-12)) exit 1
  if (!near(mass["half1"]+mass["half2"], mass["wide"], 1e-12)) exit 1
  if (!near(mass["pre"], mass["a1"], 1e-12) || !near(mass["post"], mass["b2"], 1e-12)) exit 1
  if (cs["pre"] != 0 || ce["pre"] != 1.1 || cs["post"] != 1.2 || ce["post"] != 2) exit 1
  if (cs["none"] != 2 || ce["none"] != 2 || mass["none"] != 0) exit 1
  print "cups: injected 0.3, switch shares", mass["a1"], mass["a2"], "/", mass["b1"], mass["b2"]
}' "$secret_free_dir/cups"
python3 - "$build/drainage" <<'PY'
import resource
import subprocess
import sys

child = subprocess.run([sys.argv[1], "examples/budget.drain"], check=True, capture_output=True, text=True)
observations = dict((row.split(",", 1)[0], row) for row in child.stdout.splitlines())
assert observations["run"].split(",")[-1] == "160000", observations["run"]
row = observations["balance"].split(",")
assert abs(float(row[2]) - 1.4) < 1e-10 and abs(float(row[5])) < 1e-9, row
memory = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
assert 1 <= memory < 96 * 1024, memory
print(f"Release peak RSS: {memory} KiB / 160000 cells")
PY

