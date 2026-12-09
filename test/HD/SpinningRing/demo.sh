#!/bin/bash
# Configure, build and run the SpinningRing problem, then check the conservation
# diagnostics written by the analysis output.
#
# This is a self-contained regression guard for static grid coarsening:
#   * total angular momentum must be conserved to tight tolerances in a closed,
#     torque-free box (a plain volume average of the azimuthal momentum used to
#     leak angular momentum because that momentum is the angular-momentum
#     density divided by a geometrical lever arm);
#   * mass and total energy stay within their looser tolerances;
#   * the hyperbolic CFL condition must account for the coarsening factor, so a
#     coarsened run takes substantially fewer cycles than the same problem
#     without coarsening.
#
# Usage:
#   ./demo.sh                 # build once and run the full validation matrix
#   ./demo.sh path/to.ini     # build and run a single configuration
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
IDEFIX_DIR="${IDEFIX_DIR:-$(cd "$HERE/../../.." && pwd)}"
BUILD="${BUILD_DIR:-$PWD/build-spinningring}"
mkdir -p "$BUILD"
cd "$BUILD"
if [ ! -f Makefile ]; then
  cmake "$IDEFIX_DIR" -DIdefix_PROBLEM_DIR="$HERE" -DKokkos_ENABLE_SERIAL=ON \
        -DCMAKE_BUILD_TYPE=Release > cmake.log
fi
make -j"${JOBS:-4}" > make.log

RUNROOT="$BUILD/run"
rm -rf "$RUNROOT"
mkdir -p "$RUNROOT"

# Tight angular-momentum tolerance; mass and energy tolerate the (pre-existing)
# ~1e-6 level of the finite-volume update.
LZ_TOL=1e-8
ME_TOL=1e-5
# A coarsened run must use at most this fraction of the no-coarsening cycles.
CYCLE_FRACTION=0.7

# run_one <ini> <label> : run in a dedicated dir, echo "label cycles mass Lz Etot"
run_one() {
  local ini="$1" label="$2"
  local run="$RUNROOT/$label"
  mkdir -p "$run"
  cd "$run"
  "$BUILD/idefix" -i "$ini" -nolog > idefix.log
  local cycles
  cycles="$(grep -oE "[0-9]+ cycles" idefix.log | grep -oE "[0-9]+")"
  if ! grep -q Completed idefix.log || grep -qi "nan found" idefix.log; then
    echo "ERROR: $label did not complete cleanly (see $run/idefix.log)" >&2
    return 1
  fi
  awk -v label="$label" -v cycles="$cycles" '
    NR==1{m0=$2;l0=$3;e0=$4}
    {dm=($2-m0)/m0; dl=($3-l0)/l0; de=($4-e0)/e0;
     if(dm<0)dm=-dm; if(dl<0)dl=-dl; if(de<0)de=-de;
     if(dm>mm)mm=dm; if(dl>ml)ml=dl; if(de>me)me=de}
    END{printf "%s cycles=%s mass=%.3e Lz=%.3e Etot=%.3e\n",
               label, cycles, mm, ml, me}' conservation.dat
}

# check_drifts <result-line> : assert the printed drifts satisfy the tolerances
check_drifts() {
  local line="$1"
  echo "$line" | awk -v lz="$LZ_TOL" -v me="$ME_TOL" '
    {
      fail=0
      for(i=1;i<=NF;i++){
        if($i ~ /^mass=/){v=substr($i,6)+0; if(v>me){print "mass drift "v" > "me; fail=1}}
        if($i ~ /^Lz=/){v=substr($i,4)+0;   if(v>lz){print "Lz drift "v" > "lz; fail=1}}
        if($i ~ /^Etot=/){v=substr($i,6)+0; if(v>me){print "Etot drift "v" > "me; fail=1}}
      }
      exit fail
    }'
}

if [ "$#" -ge 1 ]; then
  line="$(run_one "$1" single)"
  echo "$line"
  check_drifts "$line"
  echo "OK"
  exit 0
fi

# Full matrix. The no-coarsening run provides the reference cycle count.
ref_line="$(run_one "$HERE/idefix-nocoarse.ini" nocoarse)"
echo "$ref_line"
ref_cycles="$(echo "$ref_line" | sed -E 's/.*cycles=([0-9]+).*/\1/')"

status=0
# X2 (polar) coarsening is where the CFL speed-up is expected.
for spec in "coarsened-x2:$HERE/idefix.ini" \
            "tvdlf:$HERE/idefix-tvdlf.ini" \
            "hll:$HERE/idefix-hll.ini" \
            "roe:$HERE/idefix-roe.ini"; do
  label="${spec%%:*}"; ini="${spec##*:}"
  line="$(run_one "$ini" "$label")"
  echo "$line"
  if ! check_drifts "$line"; then status=1; fi
  cyc="$(echo "$line" | sed -E 's/.*cycles=([0-9]+).*/\1/')"
  limit="$(awk -v r="$ref_cycles" -v f="$CYCLE_FRACTION" 'BEGIN{printf "%d", r*f}')"
  if [ "$cyc" -gt "$limit" ]; then
    echo "FAIL: $label uses $cyc cycles, expected <= $limit ($CYCLE_FRACTION of $ref_cycles)" >&2
    status=1
  fi
done

# X1 (radial-direction) coarsening conserves angular momentum as well, even
# though this particular level prescription does not speed up the CFL.
x1_line="$(run_one "$HERE/idefix-x1.ini" coarsened-x1)"
echo "$x1_line"
if ! check_drifts "$x1_line"; then status=1; fi

# Counter-rotating twin rings: the total angular momentum nearly cancels, so it
# is normalised by the sum of absolute partial angular momenta. The inner and
# outer disk budgets are additionally checked against a no-coarsening reference
# to make sure a global correction cannot hide a local budget error.
# Bidirectional (r, theta) coarsening gets the looser 1e-6 global tolerance.
checker="$HERE/check_conservation.py"
twin_ref="$(run_one "$HERE/idefix-twin-nocoarse.ini" twin-nocoarse)"
echo "$twin_ref"
twin_x2="$(run_one "$HERE/idefix-twin.ini" twin-x2)"
echo "$twin_x2"
twin_bi="$(run_one "$HERE/idefix-twin-bidir.ini" twin-bidir)"
echo "$twin_bi"

if ! python3 -I "$checker" local "$RUNROOT/twin-x2" "$RUNROOT/twin-nocoarse" 2e-3 1e-5; then
  status=1
fi
if ! python3 -I "$checker" local "$RUNROOT/twin-bidir" "$RUNROOT/twin-nocoarse" 2e-3 1e-5; then
  status=1
fi
# Near-cancellation global budget (absolute-normalised), bidir tolerance 1e-6.
if ! python3 -I "$checker" single "$RUNROOT/twin-bidir" 1e-6 1e-5; then
  status=1
fi

if [ "$status" -ne 0 ]; then
  echo "SpinningRing conservation/performance validation FAILED" >&2
  exit 1
fi
echo "All SpinningRing checks passed (Lz <= $LZ_TOL, mass/Etot <= $ME_TOL)."
