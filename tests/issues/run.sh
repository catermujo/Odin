#!/usr/bin/env bash
set -eu

mkdir -p build
pushd build
ODIN=../../../odin
ODIN_FULL="$(pwd)/../../../odin"
COMMON="-define:ODIN_TEST_FANCY=false -vet -strict-style -ignore-unused-defineables -show-timings -microarch:native"
COMMON_CHECK="-define:ODIN_TEST_FANCY=false -vet -strict-style -ignore-unused-defineables -show-timings"

COMMON_NO_FILE="-define:ODIN_TEST_FANCY=false -vet -strict-style -ignore-unused-defineables"

set -x

$ODIN run ../test_issue_typeid_record_param.odin -file $COMMON
$ODIN run ../test_issue_typeid_record_param.odin -file $COMMON -o:speed


case "$(uname -s)" in
	Darwin|Linux)
		$ODIN test ../test_issue_shared_foreign_global $COMMON_NO_FILE
		$ODIN test ../test_issue_shared_foreign_global $COMMON_NO_FILE -o:speed
		$ODIN test ../test_issue_shared_foreign_global $COMMON_NO_FILE -use-separate-modules
		;;
esac

$ODIN run ../test_issue_reference_union_storage.odin -file $COMMON -debug -o:none
$ODIN run ../test_issue_reference_union_storage.odin -file $COMMON -debug -o:speed

if [[ "$(uname -s)" == Darwin ]]; then
	$ODIN test ../test_issue_objc_message_dependencies.odin -file $COMMON
fi
$ODIN check ../test_issue_when_constant_over_define -no-entry-point $COMMON_NO_FILE -define:ODIN_TEST_WHEN_GATE=true -define:ODIN_TEST_WHEN_DEFINE_ONLY=true
$ODIN check ../test_issue_deferred_gate_when_constant -no-entry-point $COMMON_NO_FILE

$ODIN check ../test_issue_deferred_build_tag_import_order/entry -collection:deferred_backend=../test_issue_deferred_build_tag_import_order/backend -no-entry-point $COMMON_NO_FILE

# Keep the byte-sensitive package split intact; COMMON's -file and style flags change this repro.
$ODIN build ../test_duplicate_nested_proc_modules -o:minimal -out:duplicate_nested_proc_modules
./duplicate_nested_proc_modules

if [[ $($ODIN check ../test_issue_union_operator_type_hint_reject.odin -file $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN test ../test_map_value_range.odin -file $COMMON -o:none
$ODIN test ../test_map_value_range.odin -file $COMMON -o:speed

# A package can have no active files for a target. Debug object generation must handle that case.
$ODIN build ../test_issue_debug_empty_package.odin -file -no-entry-point -target:js_wasm32 -build-mode:obj -debug -out:debug_empty_package.wasm.o


# Separate-module builds of the same package must use distinct intermediate objects. Use a different
# executable path for each invocation so native linkers can create their outputs concurrently.
RACE_DIR=$(mktemp -d "${TMPDIR:-/tmp}/odin-output-race.XXXXXX")
trap 'rm -rf "$RACE_DIR"' EXIT
RACE_PIDS=()
for i in $(seq 1 8); do
	$ODIN build ../test_issue_large_aggregate_ternary.odin -file $COMMON -use-separate-modules -out:"$RACE_DIR/build-$i.bin" >"$RACE_DIR/$i.log" 2>&1 &
	RACE_PIDS+=("$!")
done
RACE_STATUS=0
for pid in "${RACE_PIDS[@]}"; do
	if ! wait "$pid"; then
		RACE_STATUS=1
	fi
done
if [[ "$RACE_STATUS" -ne 0 ]]; then
	cat "$RACE_DIR"/*.log
	exit 1
fi


$ODIN check ../test_inferred_array_literal_len_cycle.odin -file -no-entry-point $COMMON_CHECK

set +e
DOC_OUTPUT=$($ODIN doc core:time Benchmark_Options 2>&1)
DOC_STATUS=$?
set -e
if [[ $DOC_STATUS -eq 1 && $(grep -F -c "Expected either a directory or a .odin file" <<< "$DOC_OUTPUT") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi


$ODIN test ../test_issue_proc_group_cached_signature.odin -file $COMMON
$ODIN test ../test_issue_proc_group_cached_signature.odin -file $COMMON -no-threaded-checker

$ODIN run ../test_issue_polymorphic_rejected_cache.odin -file $COMMON -no-threaded-checker


$ODIN run ../test_issue_polymorphic_proc_identity.odin -file $COMMON


$ODIN check ../test_recursive_maybe_comparison.odin -file $COMMON_CHECK 2>&1 | grep -F "Illegal type declaration cycle"

$ODIN run ../test_issue_nonconstant_global_broadcast.odin -file $COMMON
$ODIN run ../test_issue_nonconstant_global_union.odin -file $COMMON



case "$(uname -s)" in
	Darwin) SHARED_RUNTIME_EXT=dylib ;;
	*) SHARED_RUNTIME_EXT=so ;;
esac
$ODIN build ../test_issue_shared_runtime/library.odin -file $COMMON -debug -o:minimal -build-mode:dll -out:"$PWD/shared_runtime.$SHARED_RUNTIME_EXT"
$ODIN build ../test_issue_shared_runtime/host.odin -file $COMMON -debug -o:minimal -out:shared_runtime_host
./shared_runtime_host "$PWD/shared_runtime.$SHARED_RUNTIME_EXT"


$ODIN check ../test_issue_soa_pointer_return.odin -file $COMMON_CHECK
if [[ $($ODIN check ../test_issue_soa_pointer_return_reject.odin -file $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN test ../test_issue_recursive_poly_alias.odin -file $COMMON

if [[ $($ODIN check ../test_issue_retired_build_define.odin -file -no-entry-point $COMMON_CHECK 2>&1 | grep -c "Syntax Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN check ../test_issue_deferred_when_import -no-entry-point $COMMON_NO_FILE

if [[ $($ODIN check ../test_recursive_type_field_query.odin -file -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN check ../test_trigger_location_accept.odin -file $COMMON_CHECK -internal-ignore-panic
if [[ $($ODIN check ../test_trigger_location_import_direct.odin -file $COMMON_CHECK 2>&1 >/dev/null | grep -F -c "Triggered by import 'core:path'") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
if [[ $($ODIN check ../test_trigger_location_import_chain -no-entry-point $COMMON_NO_FILE -target:js_wasm32 2>&1 >/dev/null | grep -F -c "Triggered by import '../b'") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
if [[ $($ODIN check ../test_trigger_location_use_site.odin -file $COMMON_CHECK 2>&1 >/dev/null | grep -F -c "Triggered by use of 'trigger'") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
if [[ $($ODIN check ../test_trigger_location_reject_arg_count.odin -file $COMMON_CHECK 2>&1 >/dev/null | grep -F -c "'#panic' expects 1 or 2 arguments") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
if [[ $($ODIN check ../test_trigger_location_reject_assert_third.odin -file $COMMON_CHECK 2>&1 >/dev/null | grep -F -c "'#assert' expected a constant string as its second argument when a third argument is provided") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
if [[ $($ODIN check ../test_trigger_location_reject_outside.odin -file $COMMON_CHECK 2>&1 >/dev/null | grep -F -c "#trigger_location may only be used as an argument to '#assert' or '#panic'") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN run ../test_issue_soa_contextless_footer.odin -file $COMMON
$ODIN run ../test_issue_map_no_instrumentation.odin -file $COMMON


$ODIN check ../test_issue_deferred_build_tag_imported_constant/deferred_entry -no-entry-point $COMMON_NO_FILE
$ODIN check ../test_issue_deferred_build_tag_imported_constant/deferred_entry -no-entry-point -define:ODIN_TEST_IMPORTED_TAG=false $COMMON_NO_FILE

$ODIN run ../test_issue_soa_scalar_swizzle_assign.odin -file $COMMON
$ODIN test ../test_issue_soa_enumerated_array_field_projection.odin -file $COMMON -o:none
$ODIN test ../test_issue_soa_enumerated_array_field_projection.odin -file $COMMON -o:speed
if [[ $($ODIN test ../test_issue_soa_enum_index_reject.odin -file $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi


$ODIN check ../test_issue_build_tag_define_pkg_order -no-entry-point $COMMON_NO_FILE
$ODIN check ../test_issue_deferred_build_tag_imported_constant/entry -no-entry-point $COMMON_NO_FILE
$ODIN check ../test_issue_deferred_build_tag_imported_constant/entry -no-entry-point -define:ODIN_TEST_IMPORTED_TAG=false $COMMON_NO_FILE
if [[ $($ODIN check ../test_issue_build_tag_define_pkg_order -no-entry-point $COMMON_NO_FILE -define:ODIN_TEST_BUILD_TAG_DEFINE_PKG=false 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]] ; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_type_switch_alias.odin -file $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN check ../test_issue_build_tag_define_order -no-entry-point $COMMON_NO_FILE -define:ODIN_TEST_BUILD_TAG_DEFINE=false
if [[ $($ODIN check ../test_issue_build_tag_define_order -no-entry-point $COMMON_NO_FILE -define:ODIN_TEST_BUILD_TAG_DEFINE=true 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN check ../test_issue_when_lazy_body -no-entry-point $COMMON_NO_FILE -define:ODIN_TEST_WHEN_LAZY_BAD=false
if $ODIN check ../test_issue_when_lazy_body -no-entry-point $COMMON_NO_FILE -define:ODIN_TEST_WHEN_LAZY_BAD=true 2>&1 >/dev/null | grep -q "Syntax Error:"; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN run ../test_issue_reference_range_alias.odin -file $COMMON -debug

if [[ "$(uname -s)" == Darwin ]]; then
	$ODIN run ../test_issue_objc_register_class_name.odin -file $COMMON
fi

#########################################################################################################

# CONTRIBUTORS:
#   If your test can be run as a simple `odin test`, then please add it to
#   `test_simple.odin` instead, to keep CI performance acceptable.
#   Otherwise, add it here in the appropriate block, and make sure to
#   update `run.bat` as well.

# Some tests require a C compiler.
#   By default, it uses clang.  export ODIN_TESTS_NO_CLANG=1  to disable these tests.
#   TODO: See if we can make the tests work with gcc instead?

#########################################################################################################

#
# Build prerequisites for the simple tests:
#   (nothing to do here)
#

#########################################################################################################

#
# "odin test" - All simple tests that can be tested without special arguments or error handling:
#
$ODIN test ../test_simple.odin -file -all-packages $COMMON
$ODIN test ../test_speed.odin -file -all-packages $COMMON -o:speed
$ODIN test ../test_speed_lifetime_markers.odin -file -all-packages $COMMON -o:speed -lifetime-markers

#########################################################################################################

#
# "odin check" tests:
#

if [[ $($ODIN check ../test_issue_1909 $COMMON_CHECK 2>&1 >/dev/null | grep -c "of a built-in procedure cannot be determined") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_2602 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_3443 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 6 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_3973 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 28 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_5105_5569 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 4 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_5335 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_7421_tagged_duplicate $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: Duplicate case") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_7514 -vet-cast -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "preferred since both are integers") -eq 2 &&
      $($ODIN check ../test_issue_7514 -vet-cast -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "identical type") -eq 0 ]]; then
	echo "SUCCESSFUL 2/2"
else
	echo "SUCCESSFUL 0/2"
	exit 1
fi

$ODIN check ../test_issue_7429 $COMMON_CHECK
$ODIN check ../test_issue_7662 $COMMON_CHECK
$ODIN check ../test_issue_7260 -no-entry-point $COMMON_CHECK
$ODIN check ../test_issue_soa_no_rtti -target:freestanding_amd64_sysv -no-rtti -no-entry-point $COMMON_CHECK

if [[ $($ODIN check ../test_issue_soa_field_unroll $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_unroll_by_ref_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "cannot be made addressable") -eq 7 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_unroll_missing_return $COMMON_CHECK 2>&1 >/dev/null | grep -c "Missing return statement") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_unroll_tail_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 12 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_unroll_for_stmt_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 4 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_unroll_lane_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 5 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_unroll_soa_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 5 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_unroll_string_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 4 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_unroll_enum_no_rtti -target:freestanding_amd64_sysv -no-rtti -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_soa_of_soa $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 8 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_soa_column_not_addressable $COMMON_CHECK 2>&1 >/dev/null | grep -c "value is not addressable") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_soa_column_escape $COMMON_CHECK 2>&1 >/dev/null | grep -c "It is unsafe to return") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_signature_scope $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 14 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
if [[ $($ODIN check ../test_signature_scope $COMMON_CHECK 2>&1 >/dev/null | grep -c "It shadows the type") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_soa_slice_escape $COMMON_CHECK 2>&1 >/dev/null | grep -c "It is unsafe to return") -eq 8 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
if [[ $($ODIN check ../test_issue_soa_slice_escape_local -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Warning: It is unsafe to return 's' from a procedure, as it may refer to the stack memory of the local variable 'a'") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_soa_dynamic_literal $COMMON_CHECK 2>&1 >/dev/null | grep -c "cannot be a compound literal") -eq 4 ]] &&
   [[ $($ODIN check ../test_issue_soa_dynamic_literal $COMMON_CHECK 2>&1 >/dev/null | grep -c "Suggestion: Write a fixed set of elements") -eq 4 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_soa_conversion_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 5 ]] &&
   [[ $($ODIN check ../test_issue_soa_conversion_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "an #soa array and an array convert only") -eq 3 ]] &&
   [[ $($ODIN check ../test_issue_soa_conversion_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "'copy' copies the elements") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN test ../../core/runtime $COMMON -define:ODIN_TEST_NAMES=test_core_runtime.test_copy_soa_blocks

if [[ $($ODIN check ../test_issue_soa_split_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "'#soa_split' cannot be applied") -eq 7 ]] &&
   [[ $($ODIN check ../test_issue_soa_split_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 8 ]] &&
   [[ $($ODIN check ../test_issue_soa_split_address $COMMON_CHECK 2>&1 >/dev/null | grep -c "which is a '#soa_split' field of an #soa element") -eq 8 ]] &&
   [[ $($ODIN check ../test_issue_soa_split_address $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 10 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_array_conversion_parens $COMMON_CHECK 2>&1 >/dev/null | grep -c "needs parentheses") -eq 3 ]] &&
   [[ $($ODIN check ../test_issue_array_conversion_parens $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_8557 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Cannot cast") -eq 3 ]] &&
   [[ $($ODIN check ../test_issue_8557 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN check ../test_issue_7336 -no-entry-point $COMMON_CHECK

if [[ $($ODIN check ../test_issue_ambiguous_union_literal $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_global_when_cycle -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Contradictory global 'when'") -eq 4 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_global_when_cycle_ambiguous -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Ambiguous global 'when'") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_global_when_shadowing -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "within a global 'when' shadows") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_nesting_limit $COMMON_CHECK 2>&1 >/dev/null | grep -c "nested too deeply") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN check ../test_issue_foreign_redeclaration -no-entry-point $COMMON_CHECK
$ODIN check ../test_issue_foreign_import_attributes -no-entry-point $COMMON_CHECK

if [[ $($ODIN check ../test_issue_foreign_redeclaration_mismatch -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_ellipsis_type_call -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 6 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_integer_literal_exponent -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_imaginary_literal -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Invalid imaginary literal") -eq 7 ]] &&
   [[ $($ODIN check ../test_issue_imaginary_literal -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 7 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_escape_out_of_range -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 4 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_missing_operand_type -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Expected an operand") -eq 32 ]] &&
   [[ $($ODIN check ../test_issue_missing_operand_type -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 34 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_or_branch_postfix -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Syntax Error: 'or_") -eq 5 ]] &&
   [[ $($ODIN check ../test_issue_or_branch_postfix -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 5 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_inferred_default_overflow -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: Cannot convert numeric value") -eq 6 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN check ../test_issue_6484 -no-entry-point $COMMON_CHECK

if [[ $($ODIN check ../test_issue_6874 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN check ../test_issue_6979 -no-entry-point $COMMON_CHECK
$ODIN check ../test_issue_7012 -no-entry-point $COMMON_CHECK

if [[ $($ODIN check ../test_issue_7199 $COMMON_CHECK 2>&1 >/dev/null | grep -c "\.\.19988 chars\.\.") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_7708_mismatch $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_7304 -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "9223372036854775808 is not representable by int") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_7938 -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: Missing return statement") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_7975_7976_mismatch $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 8 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_poly_proc_value $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 4 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_poly_variadic_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 3 &&
      $($ODIN check ../test_issue_poly_variadic_errors $COMMON_CHECK 2>&1 >/dev/null | grep -cF "Cannot infer the polymorphic type '\$E' of the variadic parameter 'args'") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_poly_recursion_limit $COMMON_CHECK 2>&1 >/dev/null | grep -c "Polymorphic instantiations are nested too deeply") -eq 1 &&
      $($ODIN check ../test_issue_poly_recursion_limit_record $COMMON_CHECK 2>&1 >/dev/null | grep -c "Polymorphic instantiations are nested too deeply") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_fixed_point_scale $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 4 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_atomic_orderings -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Warning:") -eq 21 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_atomic_errors -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 11 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_atomic_access -no-entry-point -vet-atomic-access -vet-packages:test_issues $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 11 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_escape_stored_field -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Warning:") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_escape_union_loop -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Warning:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

ESCAPE_OUT=$($ODIN check ../test_issue_escape_diagnostics -no-entry-point $COMMON_CHECK 2>&1 >/dev/null)
if [[ $(grep -c "Warning:" <<< "$ESCAPE_OUT") -eq 5 &&
      $(grep -c "holds a pointer into itself" <<< "$ESCAPE_OUT") -eq 3 &&
      $(grep -c "is taken at" <<< "$ESCAPE_OUT") -eq 5 &&
      $(grep -c "'temp.allocator.data' may refer to 'temp.arena' in the stack memory of the named result 'temp'" <<< "$ESCAPE_OUT") -eq 1 &&
      $(grep -c "The call to" <<< "$ESCAPE_OUT") -eq 3 &&
      $(grep -c "returns its parameter 'mem' in '.memory' of its result" <<< "$ESCAPE_OUT") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_escape_nested_calls -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Warning:") -eq 6 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

ESCAPE_OUT=$($ODIN check ../test_issue_escape_cleared_stores -no-entry-point $COMMON_CHECK 2>&1 >/dev/null)
if [[ $(grep -c "Warning:" <<< "$ESCAPE_OUT") -eq 28 &&
      $(grep -c "local variable 'y'" <<< "$ESCAPE_OUT") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

ESCAPE_OUT=$($ODIN check ../test_issue_escape_variadic -no-entry-point $COMMON_CHECK 2>&1 >/dev/null)
if [[ $(grep -c "Warning:" <<< "$ESCAPE_OUT") -eq 10 &&
      $(grep -c "slice, and the values it refers to, only live" <<< "$ESCAPE_OUT") -eq 5 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

ESCAPE_OUT=$($ODIN check ../test_issue_escape_deferred_procs -no-entry-point $COMMON_CHECK 2>&1 >/dev/null)
if [[ $(grep -c "Warning:" <<< "$ESCAPE_OUT") -eq 8 &&
      $(grep -c "deferred by" <<< "$ESCAPE_OUT") -eq 7 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

SAFETY_OUT=$($ODIN check ../test_issue_safety_checks -no-entry-point $COMMON_CHECK 2>&1 >/dev/null)
if [[ $(grep -c "Warning:" <<< "$SAFETY_OUT") -eq 20 &&
      $(grep -c "may have been invalidated by" <<< "$SAFETY_OUT") -eq 8 &&
      $(grep -c "Warning:.*context.temp_allocator" <<< "$SAFETY_OUT") -eq 3 &&
      $(grep -c "without holding its guard" <<< "$SAFETY_OUT") -eq 9 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

ESC_MAIN_OUT=$($ODIN check ../test_issue_escape_main $COMMON_CHECK 2>&1 >/dev/null)
if [[ $(grep -c "Warning:" <<< "$ESC_MAIN_OUT") -eq 3 &&
      $(grep -c "may have been invalidated by" <<< "$ESC_MAIN_OUT") -eq 2 &&
      $(grep -c "Warning:.*context.temp_allocator" <<< "$ESC_MAIN_OUT") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_no_copy_lambda_capture.odin -file $COMMON_CHECK 2>&1 >/dev/null | grep -c "Invalid use of #no_copy value in lambda capture") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN test ../test_issue_type_info_variant_shim $COMMON -ignore-warnings
if [[ $($ODIN check ../test_issue_type_info_variant_shim -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Warning:") -eq 11 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

mkdir -p dwarf_nocall_linux dwarf_nocall_windows
$ODIN build ../test_issue_dwarf_nocall -debug -build-mode:llvm-ir -use-single-module -target:linux_amd64 -out:dwarf_nocall_linux $COMMON_CHECK
$ODIN build ../test_issue_dwarf_nocall -debug -build-mode:llvm-ir -use-single-module -target:windows_amd64 -out:dwarf_nocall_windows $COMMON_CHECK
if grep -q "cc: DW_CC_nocall" dwarf_nocall_linux/*.ll && ! grep -q "DW_CC_nocall" dwarf_nocall_windows/*.ll; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_type_info_variant_shim_duplicate -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_bit_field_tag_identity -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_8074 -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 34 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_8258 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: @(test) procedures must be declared at the file scope") -eq 4 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN test ../test_issue_invalid_tests_only $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_8294 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_5024 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_8455 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 3 ]] && [[ $($ODIN check ../test_issue_8455 $COMMON_CHECK 2>&1 >/dev/null | grep -c "it is a directory") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_8513_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN check ../test_issue_8819 $COMMON_CHECK

if [[ $($ODIN check ../test_issue_8819_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: Unreachable defer statement") -eq 2 &&
      $($ODIN check ../test_issue_8819_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: Unreachable deferred procedure call") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_polymorphic_defer $COMMON_CHECK 2>&1 >/dev/null | grep -c "parameters do not match") -eq 7 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_7947 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: Unspecialized polymorphic procedure literal") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_7502_cycle -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_8097 -no-entry-point $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: Invalid use of a polymorphic type") -eq 4 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_poly_record_unspecialized_field $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 4 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_8719 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 20 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_8719 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: An @(export) procedure must not use a blank identifier") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_8719 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Suggestion: Use the foreign symbol's name") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

# Objective-C tests target darwin, which can be checked and built for from any host
if [[ $($ODIN check ../test_issue_objc_import_missing_selector -no-entry-point -target:darwin_arm64 $COMMON_CHECK 2>&1 >/dev/null | grep -c "is required for imported Objective-C methods") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_objc_deferred_import -no-entry-point -target:darwin_arm64 $COMMON_CHECK 2>&1 >/dev/null | grep -c "cannot be used as a deferred_out procedure") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_7980 -target:darwin_arm64 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN check ../test_issue_2135_errors -target:darwin_arm64 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: 'objc_send' expected a") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

#########################################################################################################

#
# "odin build" tests:
#

$ODIN build ../test_issue_2113 $COMMON -debug

# $COMMON_CHECK, as $COMMON's -microarch:native does not apply to a darwin_arm64 cross build
$ODIN build ../test_issue_objc_class_method_calls -target:darwin_arm64 -build-mode:obj $COMMON_CHECK
$ODIN build ../test_issue_2135 -target:darwin_arm64 -build-mode:obj $COMMON_CHECK
if [[ $(uname) == Darwin ]]; then
	$ODIN run ../test_issue_2135 $COMMON
fi

if [[ $($ODIN build ../test_issue_2395 $COMMON 2>&1 >/dev/null | grep -c "Error:") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN build ../test_issue_5043 $COMMON
$ODIN build ../test_issue_8554 -build-mode:obj $COMMON
$ODIN build ../test_issue_8555 -build-mode:obj -target:linux_arm64 -target-features:contextidrel2,NeoverseV3ae,-CRC $COMMON_CHECK
$ODIN build ../test_issue_8555 -build-mode:obj -target:linux_arm32 -target-features:+slow-load-d-subreg $COMMON_CHECK
$ODIN run ../test_issue_8703 -no-entry-point $COMMON
if [[ $($ODIN build ../test_issue_8703_missing -no-entry-point $COMMON 2>&1 >/dev/null | grep -c "needs a procedure exported as 'main'") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
$ODIN run ../test_issue_8729 $COMMON
$ODIN run ../test_issue_8729_in_only $COMMON
$ODIN run ../test_issue_8729_in_only $COMMON -dynamic-map-calls
$ODIN run ../test_issue_8741 $COMMON
$ODIN run ../test_issue_1202 $COMMON
if [[ $($ODIN check ../test_issue_1202_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: The default value of a result cannot be the address of a compound literal") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
$ODIN run ../test_issue_2527 $COMMON
if [[ $($ODIN check ../test_issue_2527_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
if [[ $($ODIN check ../test_issue_2595_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 2 ]]; then
	echo "SUCCESSFUL 1/2"
else
	echo "SUCCESSFUL 0/2"
	exit 1
fi
if [[ $($ODIN check ../test_issue_2595_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: A type parameter may not have a default value") -eq 2 ]]; then
	echo "SUCCESSFUL 2/2"
else
	echo "SUCCESSFUL 0/2"
	exit 1
fi
$ODIN run ../test_issue_2678 $COMMON
$ODIN run ../test_issue_2959 $COMMON
$ODIN run ../test_issue_2975 $COMMON
if [[ $($ODIN check ../test_issue_2959_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/2"
else
	echo "SUCCESSFUL 0/2"
	exit 1
fi
if [[ $($ODIN check ../test_issue_2959_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: '..va' is in the position of parameter 'y', but '..' must expand into the variadic parameter 'items'") -eq 1 ]]; then
	echo "SUCCESSFUL 2/2"
else
	echo "SUCCESSFUL 0/2"
	exit 1
fi
if [[ $($ODIN check ../test_issue_2042_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: Overloaded procedure 'dup_1' has the same type") -eq 1 ]]; then
	echo "SUCCESSFUL 1/2"
else
	echo "SUCCESSFUL 0/2"
	exit 1
fi
if [[ $($ODIN check ../test_issue_2042_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: Ambiguous procedure group call 'two'") -eq 1 ]]; then
	echo "SUCCESSFUL 2/2"
else
	echo "SUCCESSFUL 1/2"
	exit 1
fi
if [[ $($ODIN check ../test_issue_2123_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: Cannot cast") -eq 5 ]]; then
	echo "SUCCESSFUL 1/2"
else
	echo "SUCCESSFUL 0/2"
	exit 1
fi
if [[ $($ODIN check ../test_issue_2123_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Suggestion: a bit_set and its backing integer type") -eq 4 ]]; then
	echo "SUCCESSFUL 2/2"
else
	echo "SUCCESSFUL 1/2"
	exit 1
fi
if [[ $($ODIN check ../test_issue_2221_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "cannot be applied to a '#load' without an explicit type") -eq 3 ]]; then
	echo "SUCCESSFUL 1/2"
else
	echo "SUCCESSFUL 0/2"
	exit 1
fi
if [[ $($ODIN check ../test_issue_2221_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Suggestion: '#load(") -eq 3 ]]; then
	echo "SUCCESSFUL 2/2"
else
	echo "SUCCESSFUL 1/2"
	exit 1
fi
if [[ $($ODIN check ../test_issue_1942_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: Constant declarations are not allowed within a defer statement") -eq 5 ]]; then
	echo "SUCCESSFUL 1/2"
else
	echo "SUCCESSFUL 0/2"
	exit 1
fi
if [[ $($ODIN check ../test_issue_1942_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error: Constant declarations are not allowed in the initializer of the") -eq 3 ]]; then
	echo "SUCCESSFUL 2/2"
else
	echo "SUCCESSFUL 1/2"
	exit 1
fi
if [[ $(PATH=/nonexistent $ODIN build ../test_issue_8156 -target:js_wasm32 $COMMON_CHECK 2>&1 >/dev/null | grep -c "\`wasm-ld\` is needed to link") -eq 1 ]]; then
	echo "SUCCESSFUL 1/2"
else
	echo "SUCCESSFUL 0/2"
	exit 1
fi
if [[ $(ODIN_CLANG_PATH=/nonexistent/clang $ODIN build ../test_issue_8156 $COMMON 2>&1 >/dev/null | grep -c "ODIN_CLANG_PATH is set to /nonexistent/clang") -eq 1 ]]; then
	echo "SUCCESSFUL 2/2"
else
	echo "SUCCESSFUL 1/2"
	exit 1
fi
$ODIN build ../test_issue_5097 $COMMON
$ODIN build ../test_issue_5097-2 $COMMON
$ODIN build ../test_issue_5265 $COMMON

if [[ $($ODIN build ../test_issue_5573 $COMMON 2>&1 >/dev/null | grep -c "Error:") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN build ../test_issue_6240 $COMMON 2>&1 >/dev/null | grep -c "Error:") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN build ../test_issue_6401 $COMMON 2>&1 >/dev/null | grep -c "Error:") -eq 3 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN build ../test_issue_6594 $COMMON 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN build ../test_issue_6621 $COMMON 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN build ../test_issue_7037 $COMMON -o:none

if [[ $($ODIN build ../test_issue_7073-1 $COMMON 2>&1 >/dev/null | grep -c "Error:") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN build ../test_issue_7167 $COMMON
$ODIN build ../test_issue_7188 $COMMON

if [[ $($ODIN build ../test_issue_7108 $COMMON 2>&1 >/dev/null | grep -c "Error:") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN build ../test_issue_7304 $COMMON 2>&1 >/dev/null | grep -c "9223372036854775808 is not representable by int") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ $($ODIN build ../test_issue_7598_all_entities_checked $COMMON 2>&1 >/dev/null | grep -c "Error:") -eq 4 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

#########################################################################################################

#
# "odin run" tests:
#

# 7442 is Windows only. TODO: Being in run.sh doesn't necessarily mean we're not on Windows.
#$ODIN run ../test_issue_7442 $COMMON
#$ODIN run ../test_issue_7442 $COMMON -no-crt -no-thread-local
#$ODIN run ../test_issue_7442 $COMMON -subsystem:windows
$ODIN run ../test_issue_7482 $COMMON
# 7562 is Windows only. TODO: Being in run.sh doesn't necessarily mean we're not on Windows.
#$ODIN run ../test_issue_7562 $COMMON -no-crt -no-thread-local
#$ODIN run ../test_issue_7562 $COMMON -no-crt -no-thread-local -o:speed
$ODIN run ../test_issue_7564 $COMMON
$ODIN run ../test_issue_7596 $COMMON
$ODIN run ../test_issue_7798 $COMMON

#########################################################################################################

#
# Test clang - improve error message for users that don't have it.
#

if [[ -z ${ODIN_TESTS_NO_CLANG+x} ]]; then
	if ! clang --version; then
		set +x
		echo "ERROR: clang not working. This is required for some tests."
		echo "You can disable tests that require clang:  export ODIN_TESTS_NO_CLANG=1"
		exit 1
	fi
fi

#########################################################################################################

#
# "odin test" tests with special needs, or others (e.g. "odin doc"):
#

if [[ -z ${ODIN_TESTS_NO_CLANG+x} ]]; then
	clang -c ../test_issue_5640/test_issue_5640.c -o test_issue_5640_c.o

	if [[ "$(uname)" != "NetBSD" && "$(uname)" != "OpenBSD" ]]; then
		$ODIN test ../test_issue_5640 -o:none --sanitize:address $COMMON
	else
		$ODIN test ../test_issue_5640 -o:none $COMMON
	fi
fi

if [[ -z ${ODIN_TESTS_NO_CLANG+x} ]]; then
	clang -c ../test_issue_6809_6816/test_issue_6809_6816.c -o test_issue_6809_6816_c.o -O3
	$ODIN test ../test_issue_6809_6816 -o:speed $COMMON
fi

if [[ "$(uname)" != "NetBSD" && "$(uname)" != "OpenBSD" ]]; then
	$ODIN test ../test_issue_8072 -o:minimal --sanitize:address $COMMON
fi

if [[ $($ODIN test ../test_pr_6470 -define:TEST_EXPECT_FAILURE=true $COMMON 2>&1 >/dev/null | grep -c "Error:") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN test ../test_issue_define_config $COMMON -define:DEFINE_VERSION=1.0 -define:DEFINE_MODE=true -define:DEFINE_HEX=-0x7f -define:DEFINE_MAX_U8=255 -define:DEFINE_MIN_I32=-2_147_483_648 -define:DEFINE_INTEGRAL_FLOAT=2.0 -define:DEFINE_INT_FOR_FLOAT=3 -define:DEFINE_EXPONENT=1_000e-3 -define:DEFINE_SEPARATORS=1_000_000 -define:DEFINE_RUNE=65 -define:DEFINE_ENUM=C "-define:DEFINE_QUOTED='x'" -define:DEFINE_EMPTY= "-define:DEFINE_SPACED=a b" -define:DEFINE_CSTRING=c -define:DEFINE_DISTINCT_STRING=d
DEFINE_ERRORS=(-define:DEFINE_NOT_A_NUMBER=abc -define:DEFINE_OUT_OF_RANGE=256 -define:DEFINE_TRUNCATED=1.5 -define:DEFINE_NOT_A_BOOL=T -define:DEFINE_EMPTY= -define:DEFINE_NOT_A_FIELD=C -define:DEFINE_NOT_SETTABLE=A "-define:DEFINE_QUOTED_NUMBER='1'")
if [[ $($ODIN check ../test_issue_define_config_errors -no-entry-point $COMMON_CHECK "${DEFINE_ERRORS[@]}" 2>&1 >/dev/null | grep -c "Error:") -eq 8 &&
      $($ODIN check ../test_issue_define_config_errors -no-entry-point $COMMON_CHECK "${DEFINE_ERRORS[@]}" 2>&1 >/dev/null | grep -c -- "-define:DEFINE_") -eq 8 &&
      $($ODIN check ../test_issue_define_config -no-entry-point -vet -strict-style -define:DEFINE_VERSION=1.0 -define:DEFINE_NOWHERE=1 2>&1 >/dev/null | grep -c "is unused in the project") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN check ../test_pr_7848/pkg_b ../test_pr_7848/pkg_a -no-entry-point -workspace -overlay:../test_pr_7848/overlay.json $COMMON_CHECK -export-semantics:json -export-semantics-file:pr_7848.json
$ODIN check ../test_pr_7848/pkg_b ../test_pr_7848/pkg_a -no-entry-point -workspace -overlay:../test_pr_7848/overlay.json $COMMON_CHECK -export-semantics:cbor -export-semantics-file:pr_7848.cbor
$ODIN check ../test_pr_7848/pkg_b ../test_pr_7848/pkg_a -no-entry-point -workspace -overlay:../test_pr_7848/overlay.json $COMMON_CHECK -export-semantics:cbor -export-semantics-file:pr_7848_again.cbor
cmp pr_7848.cbor pr_7848_again.cbor
$ODIN test ../test_pr_7848 $COMMON
if [[ $($ODIN test ../test_issue_7774 $COMMON 2>&1 | grep -c "atexit handler ran") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

if [[ -z ${ODIN_TESTS_NO_CLANG+x} ]]; then
	clang -c ../test_issue_7010/test_issue_7010.c -o test_issue_7010_c.o
	$ODIN test ../test_issue_7010 $COMMON
fi
$ODIN test ../test_issue_8152 $COMMON
$ODIN test ../test_issue_8152 -o:speed $COMMON

$ODIN test ../test_issue_split_globals -define:ODIN_TEST_FANCY=false -vet -strict-style -ignore-unused-defineables -microarch:native
$ODIN test ../test_issue_split_globals -define:ODIN_TEST_FANCY=false -vet -strict-style -ignore-unused-defineables -debug -microarch:native

$ODIN test ../test_issue_fast_isel_lowering $COMMON -o:none

# Both need amd64. The shuffle in the first is SSSE3, outside the `x86-64` CPU a linker compiles LTO bitcode for by default.
# The constants in the second come from the x86 lowering at -o:none.
if [[ $(uname) == Linux ]] && [[ "$(uname -m)" == "x86_64" ]] && command -v ld.lld > /dev/null; then
	$ODIN test ../test_issue_lto_target_cpu $COMMON -o:speed -lto:thin -linker:lld
	$ODIN test ../test_issue_lto_unnamed_constants $COMMON -o:none -lto:thin -linker:lld
fi

if [[ $($ODIN test ../test_issue_equal_proc_dependencies $COMMON -build-mode:obj 2>&1 | grep -ci "missing procedure") -eq 0 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
if [[ $($ODIN check ../test_issue_fixed_point_scale $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 4 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

# `asm` templates are amd64-only, so this file is empty on every other architecture
if [[ "$(uname -m)" == "x86_64" || "$(uname -m)" == "amd64" ]]; then
	if [[ $($ODIN doc ../test_issue_asm_doc_category 2>&1 | grep -c "asm templates") -eq 1 ]]; then
		echo "SUCCESSFUL 1/1"
	else
		echo "SUCCESSFUL 0/1"
		exit 1
	fi
	if [[ $($ODIN check ../test_issue_asm_deferred_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Unknown mnemonic") -eq 5 ]]; then
		echo "SUCCESSFUL 1/1"
	else
		echo "SUCCESSFUL 0/1"
		exit 1
	fi
	if [[ $($ODIN check ../test_issue_asm_target_features $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 3 &&
	      $($ODIN check ../test_issue_asm_target_features $COMMON_CHECK 2>&1 >/dev/null | grep -c "enables target feature 'avx'") -eq 3 ]]; then
		echo "SUCCESSFUL 1/1"
	else
		echo "SUCCESSFUL 0/1"
		exit 1
	fi
	if [[ $($ODIN check ../test_issue_asm_clobber_pinned_output $COMMON_CHECK 2>&1 >/dev/null | grep -c "which '#clobber' also names") -eq 3 ]]; then
		echo "SUCCESSFUL 1/1"
	else
		echo "SUCCESSFUL 0/1"
		exit 1
	fi
	if [[ $($ODIN check ../test_issue_asm_call_flow $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 1 &&
	      $($ODIN check ../test_issue_asm_call_flow $COMMON_CHECK 2>&1 >/dev/null | grep -c "can fall through the end") -eq 1 &&
	      $($ODIN check ../test_issue_asm_call_flow $COMMON_CHECK 2>&1 >/dev/null | grep -c "Warning:") -eq 0 ]]; then
		echo "SUCCESSFUL 1/1"
	else
		echo "SUCCESSFUL 0/1"
		exit 1
	fi
	if [[ $($ODIN check ../test_issue_asm_align_stack $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 4 &&
	      $($ODIN check ../test_issue_asm_align_stack $COMMON_CHECK 2>&1 >/dev/null | grep -c "must declare #align_stack") -eq 4 &&
	      $($ODIN check ../test_issue_asm_align_stack $COMMON_CHECK 2>&1 >/dev/null | grep -c "#align_stack is redundant") -eq 1 ]]; then
		echo "SUCCESSFUL 1/1"
	else
		echo "SUCCESSFUL 0/1"
		exit 1
	fi
	if [[ $($ODIN check ../test_issue_asm_call_targets $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 8 &&
	      $($ODIN check ../test_issue_asm_call_targets $COMMON_CHECK 2>&1 >/dev/null | grep -c "uses the Odin calling convention") -eq 3 &&
	      $($ODIN check ../test_issue_asm_call_targets $COMMON_CHECK 2>&1 >/dev/null | grep -c "as the target of a call") -eq 2 &&
	      $($ODIN check ../test_issue_asm_call_targets $COMMON_CHECK 2>&1 >/dev/null | grep -c "Assertion Failure") -eq 0 ]]; then
		echo "SUCCESSFUL 1/1"
	else
		echo "SUCCESSFUL 0/1"
		exit 1
	fi
	if [[ $($ODIN check ../test_issue_asm_shift_cl_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 12 &&
	      $($ODIN check ../test_issue_asm_shift_cl_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "8-bit operand pinned to") -eq 5 &&
	      $($ODIN check ../test_issue_asm_shift_cl_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "expects 3 operands, got 2") -eq 1 &&
	      $($ODIN check ../test_issue_asm_shift_cl_errors $COMMON_CHECK 2>&1 >/dev/null | grep -c "is declared but never used") -eq 1 ]]; then
		echo "SUCCESSFUL 1/1"
	else
		echo "SUCCESSFUL 0/1"
		exit 1
	fi
	if [[ $($ODIN check ../test_issue_asm_accumulator_forms $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 4 &&
	      $($ODIN check ../test_issue_asm_accumulator_forms $COMMON_CHECK 2>&1 >/dev/null | grep -c "takes no implicit accumulator") -eq 4 ]]; then
		echo "SUCCESSFUL 1/1"
	else
		echo "SUCCESSFUL 0/1"
		exit 1
	fi
fi
if [[ $($ODIN check ../test_issue_asm_writeback_errors -target:linux_arm64 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 4 &&
      $($ODIN check ../test_issue_asm_writeback_errors -target:linux_arm64 $COMMON_CHECK 2>&1 >/dev/null | grep -c "writes back its base register") -eq 1 &&
      $($ODIN check ../test_issue_asm_writeback_errors -target:linux_arm64 $COMMON_CHECK 2>&1 >/dev/null | grep -c "takes only a base register and a constant offset") -eq 1 &&
      $($ODIN check ../test_issue_asm_writeback_errors -target:linux_arm64 $COMMON_CHECK 2>&1 >/dev/null | grep -c "needs a base register") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
if [[ $($ODIN check ../test_issue_asm_baseless_errors -target:linux_arm64 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 2 &&
      $($ODIN check ../test_issue_asm_baseless_errors -target:linux_arm64 $COMMON_CHECK 2>&1 >/dev/null | grep -c "needs a base register") -eq 2 &&
      $($ODIN check ../test_issue_asm_baseless_errors -target:linux_riscv64 $COMMON_CHECK 2>&1 >/dev/null | grep -c "Error:") -eq 2 &&
      $($ODIN check ../test_issue_asm_baseless_errors -target:linux_riscv64 $COMMON_CHECK 2>&1 >/dev/null | grep -c "must be from -2048 to 2047") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
$ODIN build ../test_issue_asm_baseless_riscv -target:linux_riscv64 -build-mode:obj $COMMON_CHECK
$ODIN build ../test_issue_asm_keyword_mnemonic -target:linux_amd64 -build-mode:obj $COMMON_CHECK

$ODIN run ../test_issue_wasm_union_i128 $COMMON
$ODIN build ../test_issue_wasm_union_i128 -target:js_wasm32 -build-mode:obj $COMMON_CHECK
$ODIN build ../test_issue_wasm_union_i128 -target:js_wasm64p32 -build-mode:obj $COMMON_CHECK
$ODIN build ../test_issue_wasm_union_i128 -target:wasi_wasm32 -build-mode:obj $COMMON_CHECK
if command -v wasmtime > /dev/null; then
	$ODIN build ../test_issue_wasm_union_i128 -target:wasi_wasm32 $COMMON_CHECK
	wasmtime ./test_issue_wasm_union_i128.wasm
fi

$ODIN test ../test_lifetime_markers $COMMON -o:size -lifetime-markers

$ODIN test ../test_issue_udivmod128_zero_divisor $COMMON -integer-division-by-zero:zero
$ODIN test ../test_issue_udivmod128_zero_divisor $COMMON -integer-division-by-zero:self
$ODIN test ../test_issue_udivmod128_zero_divisor $COMMON -integer-division-by-zero:all-bits

if [[ -z ${ODIN_TESTS_NO_CLANG+x} ]]; then
	clang -c ../test_issue_sysv_abi/test_issue_sysv_abi.c -o test_issue_sysv_abi_c.o
	$ODIN test ../test_issue_sysv_abi $COMMON
fi

# A C body replaces a `weak` Odin procedure at link time
if [[ -z ${ODIN_TESTS_NO_CLANG+x} ]]; then
	clang -c ../test_issue_weak_read_only/test_issue_weak_read_only.c -o test_issue_weak_read_only_c.o
	$ODIN test ../test_issue_weak_read_only $COMMON
fi

# AVX-512 asked for through -target-features on the default microarch; needs a CPU that has it
if [[ -z ${ODIN_TESTS_NO_CLANG+x} ]]; then
	if grep -qw avx512f /proc/cpuinfo 2>/dev/null; then
		clang -c ../test_issue_avx512_vector_abi/test_issue_avx512_vector_abi.c -o test_issue_avx512_vector_abi_c.o -mavx512f
		$ODIN test ../test_issue_avx512_vector_abi $COMMON_CHECK -target-features:avx512f
	fi
fi

# 32-byte vectors in YMM registers, both sides built with AVX2; needs a CPU that has it
if [[ -z ${ODIN_TESTS_NO_CLANG+x} ]]; then
	if grep -qw avx2 /proc/cpuinfo 2>/dev/null; then
		clang -c ../test_issue_sysv_wide_vectors/test_issue_sysv_wide_vectors.c -o test_issue_sysv_wide_vectors_c.o -mavx2
		$ODIN test ../test_issue_sysv_wide_vectors $COMMON_CHECK -microarch:haswell
	fi
fi

$ODIN test ../test_issue_disabled_proc_value $COMMON -disable-assert

$ODIN build ../test_issue_wasi_wasm64p32_target -target:wasi_wasm32 -build-mode:obj $COMMON_CHECK
$ODIN build ../test_issue_wasi_wasm64p32_target -target:wasi_wasm64p32 -build-mode:obj $COMMON_CHECK
if command -v wasmtime > /dev/null; then
	for target in wasi_wasm32 wasi_wasm64p32; do
		for microarch in generic mvp; do
			$ODIN build ../test_issue_wasi_wasm64p32_target -target:$target -microarch:$microarch $COMMON_CHECK
			wasmtime run --dir . --env ODIN_WASI_TEST=value ./test_issue_wasi_wasm64p32_target.wasm first second
		done
	done
fi

$ODIN run ../test_issue_8177 $COMMON
$ODIN build ../test_issue_8177 -target:js_wasm64p32 -build-mode:obj $COMMON_CHECK
$ODIN build ../test_issue_8177 -target:wasi_wasm64p32 -build-mode:obj $COMMON_CHECK
if command -v wasmtime > /dev/null; then
	$ODIN build ../test_issue_8177 -target:wasi_wasm64p32 $COMMON_CHECK
	wasmtime run ./test_issue_8177.wasm
fi

# wasm32 C vectors, both sides without and with simd128; needs wasmtime and a clang that targets wasm32
if [[ -z ${ODIN_TESTS_NO_CLANG+x} ]] && command -v wasmtime > /dev/null; then
	for simd in "" simd128; do
		if clang --target=wasm32 ${simd:+-m$simd} -c ../test_issue_wasm_c_vectors/test_issue_wasm_c_vectors.c -o test_issue_wasm_c_vectors_c.o 2> /dev/null; then
			$ODIN build ../test_issue_wasm_c_vectors -target:wasi_wasm32 ${simd:+-target-features:$simd} $COMMON_CHECK
			wasmtime run ./test_issue_wasm_c_vectors.wasm
		fi
	done
fi
rm -rf issue_7990
mkdir -p issue_7990/test_issue_7990/build issue_7990/test_issue_7990/deep/build issue_7990/directory.data issue_7990/collision issue_7990/.hiddendir
cp ../test_issue_7990/test_issue_7990.odin issue_7990/test_issue_7990/
cp ../test_issue_7990/.hidden.odin issue_7990/
cp ../test_issue_7990/directory.data/main.odin issue_7990/directory.data/
cp ../test_issue_7990/collision.odin issue_7990/
cp ../test_issue_7990/.hiddendir/main.odin issue_7990/.hiddendir/

pushd issue_7990/test_issue_7990/build
"$ODIN_FULL" build ..
test -f test_issue_7990
popd

pushd issue_7990/test_issue_7990/deep/build
"$ODIN_FULL" build ../..
test -f test_issue_7990
popd

$ODIN build issue_7990/directory.data
test -f directory.data

$ODIN build issue_7990/.hiddendir
test -f .hiddendir

"$ODIN_FULL" build issue_7990/.hidden.odin -file
test -f .hidden

pushd issue_7990
"$ODIN_FULL" build collision.odin -file
# This script could be run on Windows as well.
test -f collision.bin || test -f collision.exe
popd

"$ODIN_FULL" build issue_7990/collision.odin -file
test -f collision || test -f collision.exe
test ! -e collision.bin

mkdir -p links
ln -s ../issue_7990/.hiddendir links/spelled_link
$ODIN build links/spelled_link
test -f spelled_link || test -f spelled_link.exe

if [[ $($ODIN build issue_7990/.hiddendir -out:no_such_dir/x 2>&1 | grep -c "does not exist") -eq 1 &&
      $($ODIN build issue_7990/.hiddendir -out:issue_7990 2>&1 | grep -c "is a directory") -eq 1 &&
      $($ODIN build issue_7990/.hiddendir -out:no_such_dir/ 2>&1 | grep -c "give a file name") -eq 1 &&
      $($ODIN build issue_7990/collision.odin -file -out:issue_7990/collision.odin 2>&1 | grep -c "would overwrite the input") -eq 1 &&
      $($ODIN build issue_7990/.hiddendir -build-mode:llvm-ir -out:x.ll 2>&1 | grep -c "existing directory") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
test ! -e no_such_dir

$ODIN build issue_7990/.hiddendir -build-mode:dll -out:no_extension
test -f no_extension.so || test -f no_extension.dylib || test -f no_extension.dll

DIRECTIVES_OUT=$($ODIN check ../test_paths_directives -no-entry-point $COMMON_CHECK 2>&1 || true)
if [[ $(echo "$DIRECTIVES_OUT" | grep -c "it contains a NUL byte") -eq 1 &&
      $(echo "$DIRECTIVES_OUT" | grep -c "Unknown library collection") -eq 1 &&
      $(echo "$DIRECTIVES_OUT" | grep -c "Error:") -eq 2 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

$ODIN check ../test_paths_load_directory_subdirs -no-entry-point $COMMON_CHECK
if [[ $($ODIN check ../test_paths_load_directory_subdirs -no-entry-point $COMMON_CHECK 2>&1 | grep -c "Warning: load_directory - directory holds only subdirectories") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi

rm -rf identity
cp -R ../test_paths_identity identity
ln -s pkg identity/alias
$ODIN build identity/main -out:identity_main $COMMON
./identity_main
mkdir identity/loaddir/files
echo b > identity/loaddir/files/b.txt
echo a > identity/loaddir/files/a.txt
echo z > identity/loaddir/z_target.txt
ln -s ../z_target.txt identity/loaddir/files/c_link.txt
$ODIN build identity/loaddir -out:identity_loaddir $COMMON
[[ "$(./identity_loaddir)" == $'a.txt\nb.txt\nc_link.txt' ]]
mkdir -p identity/r4/d identity/r4/src
mv identity/reached/f.odin identity/r4/src/f.odin
cp -R identity/helper identity/r4/d/helper
ln -s ../src/f.odin identity/r4/d/f.odin
$ODIN build identity/r4/d -out:identity_reached $COMMON
./identity_reached

QDIR='q "x" \y'
rm -rf "$QDIR"
mkdir "$QDIR"
$ODIN build ../test_paths_quoting $COMMON '-define:S=a"b"' '-define:T=c d\' "-out:$QDIR/q 100%s"
"./$QDIR/q 100%s"
$ODIN build ../test_paths_quoting $COMMON '-define:S=a"b"' '-define:T=c d\' -build-mode:lib "-out:$QDIR/q 100%s.a"
[[ -f "$QDIR/q 100%s.a" ]]

rm -rf tempfiles
mkdir -p tempfiles/dll
echo keep > tempfiles/t-helper.ll
echo keep > tempfiles/dll/t-helper.o
$ODIN build ../test_paths_tempfiles $COMMON -out:tempfiles/t
./tempfiles/t
$ODIN build ../test_paths_tempfiles $COMMON -build-mode:dll -out:tempfiles/dll/t.so
[[ -f tempfiles/t-helper.ll ]]
[[ -f tempfiles/dll/t-helper.o ]]

rm -rf needed
mkdir -p needed
cp -R ../test_paths_needed/lib ../test_paths_needed/app needed/
if [[ $(uname) == Darwin ]]; then
	$ODIN build ../test_paths_needed/darwin $COMMON -out:needed/darwin_system_dylib
	./needed/darwin_system_dylib
elif command -v readelf > /dev/null; then
	$ODIN build needed/lib $COMMON -build-mode:dll -out:needed/lib/libtpneeded.so
	$ODIN build needed/app $COMMON -out:needed/lib/app
	./needed/lib/app
	[[ $(readelf -d needed/lib/app | grep -c -F '[libtpneeded.so]') -eq 1 ]]
fi

# With separate modules, an ELF executable must not replace the runtime of a shared library it links.
# Odin's own symbols are named `pkg::name`. Neither binary exports any (as with a single module).
if [[ $(uname) != Darwin ]] && command -v readelf > /dev/null; then
	rm -rf issue_4273
	cp -R ../test_issue_4273 issue_4273
	$ODIN build issue_4273/lib $COMMON -use-separate-modules -build-mode:dll -out:issue_4273/lib/libissue4273.so
	$ODIN build issue_4273/app $COMMON -use-separate-modules -out:issue_4273/lib/app
	./issue_4273/lib/app
	[[ $(readelf --dyn-syms -W issue_4273/lib/libissue4273.so issue_4273/lib/app | grep -c -F '::') -eq 0 ]]
fi

SYMBOLIZER=""
for candidate in llvm-symbolizer-22 llvm-symbolizer-21 llvm-symbolizer-20 llvm-symbolizer-19 llvm-symbolizer; do
	if command -v $candidate > /dev/null; then
		SYMBOLIZER=$candidate
		break
	fi
done
if [[ $(uname) != Darwin ]] && [[ -n $SYMBOLIZER ]] && command -v nm > /dev/null; then
	$ODIN build ../test_paths_debug $COMMON -debug -out:debug_names
	DEBUG_ADDR=$(nm debug_names | grep ' lib::hello$' | awk '{print $1}')
	[[ $($SYMBOLIZER --obj=debug_names 0x$DEBUG_ADDR | grep -c -F 'test_paths_debug/lib/main.odin:') -eq 1 ]]
fi

rm -rf sdk_loop walk_outside walk_cache
mkdir -p sdk_loop/lib walk_outside walk_cache/.odin-cache
ln -s .. sdk_loop/lib/up
if command -v timeout > /dev/null; then
	WALK_STATUS=0
	timeout 120 $ODIN build ../test_paths_debug -target:windows_amd64 -linker:lld -windows-sdk-root:sdk_loop -out:walk.exe > /dev/null 2>&1 || WALK_STATUS=$?
	[[ $WALK_STATUS -ne 124 ]]
fi
echo keep > walk_outside/keep.txt
printf '0' > walk_outside/cache.lock
printf 'ODNC' > walk_outside/manifest.odinc
CACHE_LINK=walk_cache/.odin-cache/outside-0123456789abcdef
ln -s ../../walk_outside "$CACHE_LINK"
echo keep > walk_cache/.odin-cache/keep.txt
(cd walk_cache && "$ODIN_FULL" clear-cache)
[[ -f walk_cache/.odin-cache/keep.txt && -L "$CACHE_LINK" ]]
if "$ODIN_FULL" clear-cache "$CACHE_LINK"; then exit 1; fi
[[ -f walk_outside/keep.txt && -f walk_outside/manifest.odinc ]]

ROOT_OUT="$($ODIN root)"
ODIN_ROOT="$ROOT_OUT" $ODIN check ../test_paths_debug $COMMON_CHECK
ODIN_ROOT="$ROOT_OUT//" $ODIN check ../test_paths_debug $COMMON_CHECK
ODIN_ROOT="${ROOT_OUT%/}" $ODIN check ../test_paths_debug $COMMON_CHECK
rm -f "space_out "
$ODIN build ../test_paths_debug $COMMON "-out:space_out "
[[ -f "space_out " ]]

rm -rf cache_test
mkdir -p cache_test/src
cp -R ../test_paths_debug/. cache_test/src/
$ODIN build cache_test/src -incremental -out:cache_test/app
rm cache_test/app
CACHE_OUT=$($ODIN build cache_test/src -incremental -show-timings -out:cache_test/app 2>&1)
grep -Eq 'LLVM modules: [1-9][0-9]* skipped, 0 generated' <<< "$CACHE_OUT"
[[ $(./cache_test/app) == "hello world" ]]

printf '%s\n' 'package lib' 'hello :: proc() -> string { return "changed" }' > cache_test/src/lib/main.odin
CACHE_OUT=$($ODIN build cache_test/src -incremental -show-timings -out:cache_test/app 2>&1)
grep -Eq 'Object cache: [1-9][0-9]* reused, [1-9][0-9]* generated' <<< "$CACHE_OUT"
[[ $(./cache_test/app) == "changed" ]]
$ODIN build cache_test/src -verify-incremental -out:cache_test/app

CACHE_OUT=$($ODIN run -incremental:cache_test/custom -out:cache_test/run cache_test/src -- arg)
[[ "$CACHE_OUT" == "changed" ]]
$ODIN test ../test_issue_split_globals -incremental:cache_test/custom -out:cache_test/test
"$ODIN_FULL" clear-cache cache_test/.odin-cache
[[ ! -e cache_test/.odin-cache && -d cache_test/custom ]]
"$ODIN_FULL" clear-cache cache_test/custom
[[ ! -e cache_test/custom && -f cache_test/app ]]

PREFIX_DIR="$(cd ../test_paths_prefix_map && pwd -P)"
$ODIN build ../test_paths_prefix_map $COMMON -debug "-path-prefix-map:..=wrong" "-path-prefix-map:$ROOT_OUT=root" "-path-prefix-map:../test_paths_prefix_map=src" -out:prefix_map
./prefix_map
if grep -qaF "$PREFIX_DIR" prefix_map; then exit 1; fi
if grep -qaF "${ROOT_OUT%/}" prefix_map; then exit 1; fi

rm -rf deps_test
mkdir -p 'deps_test/q"x b#$'
cp -R ../test_paths_deps/. 'deps_test/q"x b#$/'
$ODIN build 'deps_test/q"x b#$' $COMMON -export-dependencies:make -export-dependencies-file:deps.d -out:deps
grep -qF 'q"x\ b\#$$/data.txt' deps.d
$ODIN build 'deps_test/q"x b#$' $COMMON -export-dependencies:json -export-dependencies-file:deps.json -out:deps
grep -qF 'q\"x b#$/data.txt"' deps.json

$ODIN build ../test_paths_deps -build-mode:obj -use-single-module -show-more-timings '-out:timing"label.o' -export-timings:json -export-timings-file:timings.json
$ODIN run ../test_export_timings.odin -file $COMMON

printf '#!/bin/sh\nexit 128\n' > fake_cc_128
printf '#!/bin/sh\nkill -TERM $$\n' > fake_cc_sig
chmod +x fake_cc_128 fake_cc_sig
if ODIN_CLANG_PATH="$PWD/fake_cc_128" $ODIN build ../test_paths_debug $COMMON -out:fake_link; then exit 1; fi
SIG_OUT=$(ODIN_CLANG_PATH="$PWD/fake_cc_sig" $ODIN build ../test_paths_debug $COMMON -out:fake_link 2>&1 || true)
grep -q "terminated by signal 15" <<< "$SIG_OUT"

SB=../test_paths_sandbox
LOAD_OUT=$($ODIN check $SB/load -no-entry-point -sandbox-root:$SB/load -collection:foo=$SB/coll 2>&1 || true)
FOREIGN_OUT=$($ODIN check $SB/foreign -no-entry-point -sandbox-root:$SB/foreign 2>&1 || true)
ROOTS_OUT=$($ODIN check $SB/roots -no-entry-point -sandbox-root:$SB/roots 2>&1 || true)
MAIN_OUT=$($ODIN check $SB/roots -no-entry-point -sandbox-root:../test_issue_6165 2>&1 || true)
if [[ $(echo "$LOAD_OUT" | grep -c "is outside every -sandbox-root") -eq 8 &&
      $(echo "$LOAD_OUT" | grep -c "it contains a NUL byte") -eq 1 &&
      $(echo "$LOAD_OUT" | grep -c "collection and every -sandbox-root") -eq 2 &&
      $(echo "$LOAD_OUT" | grep -c "Error:") -eq 11 &&
      $(echo "$FOREIGN_OUT" | grep -c "must be a name, not a path") -eq 2 &&
      $(echo "$FOREIGN_OUT" | grep -c "is outside every -sandbox-root") -eq 1 &&
      $(echo "$ROOTS_OUT" | grep -c "is outside every -sandbox-root") -eq 2 &&
      $(echo "$MAIN_OUT" | grep -c "The main package") -eq 1 ]]; then
	echo "SUCCESSFUL 1/1"
else
	echo "SUCCESSFUL 0/1"
	exit 1
fi
$ODIN check $SB/foreign -no-entry-point
$ODIN check $SB/roots -no-entry-point
$ODIN check $SB/roots -no-entry-point -sandbox-root:$SB/roots -sandbox-root:../../..
rm -rf sb_link
mkdir -p sb_link/root
printf 'ok\n' > sb_link/root/x.txt
ln -sfn "$PWD/sb_link" sb_link/root/up
printf 'package sb_link\n\nA :: #load("up/root/x.txt", string)\nB :: #exists("up/root/missing.txt")\n\n#assert(A == "ok\\n")\n#assert(!B)\n' > sb_link/root/main.odin
$ODIN check sb_link/root -no-entry-point -sandbox-root:sb_link/root

#########################################################################################################

if [[ ! -z ${ODIN_TESTS_NO_CLANG+x} ]]; then
	echo "!!! WARNING !!! Tests that require clang have been skipped"
fi

#########################################################################################################

set +x

popd
rm -rf build

echo "Issue tests successful."
