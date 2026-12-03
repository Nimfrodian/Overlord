"""Tests of dbc_gen.py. Run with: python -m unittest discover -s scripts"""

import contextlib
import io
import os
import re
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dbc_gen  # noqa: E402


def read(path):
    with open(path, "r", encoding="latin-1", newline="") as f:
        return f.read()


def write(path, text):
    with open(path, "w", encoding="latin-1", newline="") as f:
        f.write(text)


def is_dmas_line(line, dmas_ids):
    return bool(re.match(r"(VAL_TABLE_ DMAS_|VAL_ \d+ DMAS_|SIG_VALTYPE_ \d+ DMAS_|BO_ \d+ DMAS_)", line)
                or re.match(r"CM_ (BO_|SG_) (\d+) ", line) and int(re.match(r"CM_ (?:BO_|SG_) (\d+) ", line).group(1)) in dmas_ids)


class Sources(object):
    """A copy of the sources and the DBC that a test can damage"""

    def __init__(self, testcase):
        self.dir = tempfile.mkdtemp()
        testcase.addCleanup(shutil.rmtree, self.dir, True)
        self.schema = os.path.join(self.dir, "rtdb_vars.h")
        self.dmas = os.path.join(self.dir, "dmas.h")
        self.types = os.path.join(self.dir, "rtdb_types.h")
        self.dbc = os.path.join(self.dir, "CAN_database.dbc")
        shutil.copy(dbc_gen.DEFAULT_SCHEMA, self.schema)
        shutil.copy(dbc_gen.DEFAULT_DMAS, self.dmas)
        shutil.copy(dbc_gen.DEFAULT_RTDB_TYPES, self.types)
        shutil.copy(dbc_gen.DEFAULT_DBC, self.dbc)

    def args(self, *extra):
        return list(extra) + ["--schema", self.schema, "--dmas", self.dmas, "--rtdb-types", self.types, "--dbc", self.dbc]

    def replace(self, path, old, new, count=1):
        text = read(path).replace("\r\n", "\n")
        self.assert_contains(text, old)
        write(path, text.replace(old, new, count))

    @staticmethod
    def assert_contains(text, snippet):
        if snippet not in text:
            raise AssertionError("test setup: '%s' not found" % snippet)


def run_main(args):
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = dbc_gen.main(args)
    return code, out.getvalue(), err.getvalue()


class RepositoryDbcTest(unittest.TestCase):
    def test_dbc_of_the_repository_is_up_to_date(self):
        code, out, err = run_main(["--check"])
        self.assertEqual(0, code, out + err)


class ErrorDbcTest(unittest.TestCase):
    def test_error_values_map_to_exact_sites_and_rtdb_formula(self):
        can_id, modules, grouped, severity = dbc_gen.load_error_model()
        text = dbc_gen.update_error_dbc(read(dbc_gen.DEFAULT_DBC), (can_id, modules, grouped, severity))
        self.assertIn("BO_ 96 Overlord_Error: 8", text)
        self.assertIn("SG_ ERRH_module M : 0|8@1+", text)
        self.assertIn("SG_ ERRH_error_MBCM m%d : 16|16@1+" % modules["MODULE_MBCM"], text)
        entries = grouped["MODULE_MBCM"]
        first = next(label for _, label in entries if label.startswith("ERRID_MBCM_MB1_RUN_RELAY_UART "))
        second = next(label for _, label in entries if label.startswith("ERRID_MBCM_MB1_RUN_RELAY_UART_2 "))
        self.assertNotEqual(first.split()[-1], second.split()[-1])
        for label in (first, second):
            path, line = label.split()[-1].rsplit(":", 1)
            self.assertIn(label.split()[0], read(os.path.join(dbc_gen.REPO_DIR, path)).splitlines()[int(line) - 1])
        rtdp = dbc_gen.read_file(os.path.join(dbc_gen.REPO_DIR, "lib", "rtdp", "rtdp.h"))
        types = dbc_gen.read_file(dbc_gen.DEFAULT_RTDB_TYPES)
        api = dbc_gen.parse_define(rtdp, "RTDP_API_RTDB_GETVAR_U32", "rtdp.h")
        base_api = dbc_gen.parse_define(rtdp, "RTDP_API_RTDB_UNKNOWN_U32", "rtdp.h")
        stride = dbc_gen.parse_define(rtdp, "RTDP_DIAG_ERROR_STRIDE_U32", "rtdp.h")
        error = dict(dbc_gen.parse_enum(types, "rtdb_error_t", "rtdb_types.h"))["RTDB_ERR_CRC_MISMATCH"]
        expected = 256 + (api - base_api) * stride + error
        self.assertTrue(any(value == expected and "RTDP_API_RTDB_GETVAR_U32 RTDB_ERR_CRC_MISMATCH" in label
                            for value, label in grouped["MODULE_RTDB"]))
        self.assertEqual(text, dbc_gen.update_error_dbc(text, (can_id, modules, grouped, severity)))

    def test_parser_ignores_comments_and_strings(self):
        text = '''const char* s = "http://host/errh_reportError(1,2,3,4,5)";
// errh_reportError(1,2,3,4,5);
errh_reportError(ERRH_WARNING, MODULE_MBCM, 0, 0, ERRID_MBCM_MB1_RUN_RELAY_UART);
'''
        calls = list(dbc_gen.report_calls(text, "fixture.cpp"))
        self.assertEqual(1, len(calls))
        self.assertEqual(3, calls[0][1])

    def test_collision_with_existing_can_message_is_rejected(self):
        model = dbc_gen.load_error_model()
        with self.assertRaisesRegex(dbc_gen.SchemaError, "CAN ID"):
            dbc_gen.update_error_dbc("BO_ 96 Other: 8 Node\n", model)

    def test_reused_id_and_unsupported_expression_are_rejected(self):
        with tempfile.TemporaryDirectory() as root:
            for folder in ("src", "lib", "include", os.path.join("components", "rtdb", "include")):
                shutil.copytree(os.path.join(dbc_gen.REPO_DIR, folder), os.path.join(root, folder))
            path = os.path.join(root, "lib", "canm", "canm.cpp")
            original = read(path)
            first = "ERRID_CANM_INIT_ERRH_MODULE_ALREADY_INIT"
            second = "ERRID_CANM_INIT_ERRH_POINTER_IS_NULL"
            write(path, original.replace(second, first))
            with self.assertRaisesRegex(dbc_gen.SchemaError, "reused"):
                dbc_gen.load_error_model(root)
            write(path, original.replace(second, second + " + 1"))
            with self.assertRaisesRegex(dbc_gen.SchemaError, "unsupported error ID expression"):
                dbc_gen.load_error_model(root)
            write(path, original)
            ids = os.path.join(root, "lib", "canm", "canm.h")
            text = read(ids)
            write(ids, text.replace("#define " + second, "#define " + second + "_OTHER", 1) +
                  "\n#define " + second + " (3)\n")
            with self.assertRaisesRegex(dbc_gen.SchemaError, "explicit decimal"):
                dbc_gen.load_error_model(root)
            write(ids, re.sub(r"(#define ERRID_CANM_INIT_ERRH_POINTER_IS_NULL)\s+3",
                              r"\g<1> 2", text, count=1))
            with self.assertRaisesRegex(dbc_gen.SchemaError, "duplicate or invalid"):
                dbc_gen.load_error_model(root)
            write(ids, text)
            other_header = os.path.join(root, "include", "diom.h")
            other_text = read(other_header)
            write(other_header, other_text + "\n#define ERRID_CANM_OTHER_SITE 3 // duplicate value\n")
            with self.assertRaisesRegex(dbc_gen.SchemaError, "duplicate or invalid"):
                dbc_gen.load_error_model(root)
            write(other_header, other_text)
            path = os.path.join(root, "lib", "rtdp", "rtdp.cpp")
            text = read(path)
            write(path, text.replace("RTDP_DIAG_ERROR_STRIDE_U32 + Error_E",
                                     "RTDP_DIAG_ERROR_STRIDE_U32 + Error_E + 1"))
            with self.assertRaisesRegex(dbc_gen.SchemaError, "mapping does not match"):
                dbc_gen.load_error_model(root)


class GenerationTest(unittest.TestCase):
    def setUp(self):
        self.model = dbc_gen.load_model(dbc_gen.DEFAULT_SCHEMA, dbc_gen.DEFAULT_DMAS, dbc_gen.DEFAULT_RTDB_TYPES)
        self.dbc = read(dbc_gen.DEFAULT_DBC).replace("\r\n", "\n")

    def test_generating_twice_changes_nothing(self):
        once = dbc_gen.update_dbc(self.dbc, self.model)
        self.assertEqual(once, dbc_gen.update_dbc(once, self.model))

    def test_result_does_not_depend_on_what_dmas_looked_like_before(self):
        generated = dbc_gen.update_dbc(self.dbc, self.model)
        without_dmas = [line for line in generated.split("\n")
                        if not (re.match(r"[ \t]+SG_ DMAS_", line) or is_dmas_line(line, self.model_ids()))]
        # also takes away the messages' signals and comments, what is left must still be extended to the same result
        stripped = "\n".join(without_dmas)
        regenerated = dbc_gen.update_dbc(stripped, self.model)
        self.assertEqual(sorted(l for l in generated.split("\n") if l.strip()), sorted(l for l in regenerated.split("\n") if l.strip()))
        self.assertEqual(regenerated, dbc_gen.update_dbc(regenerated, self.model))

    def model_ids(self):
        return {self.model.cmd_base + value for _, value in self.model.types} | {
            self.model.res_base + value for _, value in self.model.types}

    def test_everything_that_is_not_dmas_is_kept_in_order(self):
        generated = dbc_gen.update_dbc(self.dbc, self.model)
        ids = set(m for m in range(0x10, 0x30))

        def others(text):
            kept, in_dmas = [], False
            for line in text.split("\n"):
                if re.match(r"BO_ \d+ DMAS_", line):
                    in_dmas = True
                    continue
                if in_dmas and (re.match(r"[ \t]+SG_ ", line) or line.strip() == ""):
                    continue
                in_dmas = False
                if re.match(r"[ \t]+SG_ DMAS_", line) or is_dmas_line(line, ids):
                    continue
                kept.append(line)
            return [line for line in kept if line.strip()]

        self.assertEqual(others(self.dbc), others(generated))

    def test_all_variables_and_types_are_in_the_dbc(self):
        generated = dbc_gen.update_dbc(self.dbc, self.model)
        for name, _, size in self.model.variables:
            self.assertIn(name, generated)
        for type_name, value in self.model.types:
            suffix = dbc_gen.VALUE_TYPES[type_name][0]
            self.assertIn("BO_ %d DMAS_cmd_msg_%s:" % (self.model.cmd_base + value, suffix), generated)
            self.assertIn("BO_ %d DMAS_res_msg_%s:" % (self.model.res_base + value, suffix), generated)

    def test_array_sizes_are_in_the_variable_table(self):
        generated = dbc_gen.update_dbc(self.dbc, self.model)
        self.assertIn('"RTDB_CANM_S_RXRELAYINVERTREQ [128 elements]"', generated)
        self.assertIn('"RTDB_DIOM_X_INPUTSTATES"', generated)

    def test_line_endings_of_the_dbc_are_kept(self):
        for newline in ("\n", "\r\n"):
            with self.subTest(newline=repr(newline)):
                text = dbc_gen.with_line_endings(dbc_gen.update_dbc(self.dbc, self.model), self.dbc.replace("\n", newline))
                self.assertEqual(newline == "\r\n", "\r\n" in text)
                self.assertEqual(0, text.replace("\r\n", "").count("\r"))


class CommandLineTest(unittest.TestCase):
    def test_update_makes_the_dbc_current_and_check_does_not_touch_it(self):
        sources = Sources(self)
        sources.replace(sources.schema, "RTDB_DIOM_X_INPUTSTATES,", "RTDB_DIOM_X_INPUTSTATES,\n    RTDB_DIOM_X_NEW,")
        sources.replace(sources.schema, "constexpr uint32_t RTDB_DIOM_X_INPUTSTATES_SIZE = 1;",
                        "constexpr uint32_t RTDB_DIOM_X_INPUTSTATES_SIZE = 1;\nconstexpr uint32_t RTDB_DIOM_X_NEW_SIZE = 7;")
        before = read(sources.dbc)

        code, out, _ = run_main(sources.args("--check"))
        self.assertEqual(1, code)
        self.assertIn("stale", out)
        self.assertEqual(before, read(sources.dbc))

        code, out, _ = run_main(sources.args())
        self.assertEqual(0, code)
        self.assertIn("RTDB_DIOM_X_NEW [7 elements]", read(sources.dbc))

        self.assertEqual(0, run_main(sources.args("--check"))[0])
        stable = read(sources.dbc)
        self.assertEqual(0, run_main(sources.args())[0])
        self.assertEqual(stable, read(sources.dbc))

    def test_dbc_is_not_touched_when_the_sources_cannot_be_parsed(self):
        sources = Sources(self)
        sources.replace(sources.schema, "constexpr uint32_t RTDB_DIOM_X_INPUTSTATES_SIZE = 1;\n", "")
        before = read(sources.dbc)
        code, _, err = run_main(sources.args())
        self.assertEqual(2, code)
        self.assertIn("RTDB_DIOM_X_INPUTSTATES", err)
        self.assertEqual(before, read(sources.dbc))

    def test_missing_files_are_reported(self):
        sources = Sources(self)
        os.remove(sources.dmas)
        code, _, err = run_main(sources.args("--check"))
        self.assertEqual(2, code)
        self.assertIn("cannot read", err)


class SchemaErrorTest(unittest.TestCase):
    def assert_refused(self, change, expected_text):
        sources = Sources(self)
        change(sources)
        code, _, err = run_main(sources.args("--check"))
        self.assertEqual(2, code, err)
        self.assertIn(expected_text, err)

    def test_id_without_size(self):
        self.assert_refused(lambda s: s.replace(s.schema, "constexpr uint32_t RTDB_CANM_S_TXGPIOSTATES_SIZE = 32;\n", ""),
                            "RTDB_CANM_S_TXGPIOSTATES_SIZE")

    def test_size_without_id(self):
        self.assert_refused(lambda s: s.replace(s.schema, "} // namespace rtdb", "constexpr uint32_t RTDB_UNKNOWN_SIZE = 3;\n} // namespace rtdb"),
                            "RTDB_UNKNOWN_SIZE")

    def test_size_that_is_not_a_number(self):
        self.assert_refused(lambda s: s.replace(s.schema, "RTDB_CANM_S_TXGPIOSTATES_SIZE = 32", "RTDB_CANM_S_TXGPIOSTATES_SIZE = SOME_MACRO"),
                            "not an integer")

    def test_size_of_zero_or_too_large_for_the_index(self):
        self.assert_refused(lambda s: s.replace(s.schema, "RTDB_CANM_S_TXGPIOSTATES_SIZE = 32", "RTDB_CANM_S_TXGPIOSTATES_SIZE = 0"),
                            "16 bit element index")
        self.assert_refused(lambda s: s.replace(s.schema, "RTDB_CANM_S_TXGPIOSTATES_SIZE = 32", "RTDB_CANM_S_TXGPIOSTATES_SIZE = 65537"),
                            "16 bit element index")

    def test_size_defined_twice(self):
        self.assert_refused(lambda s: s.replace(s.schema, "} // namespace rtdb", "constexpr uint32_t RTDB_CANM_S_TXGPIOSTATES_SIZE = 4;\n} // namespace rtdb"),
                            "defined twice")

    def test_id_defined_twice(self):
        self.assert_refused(lambda s: s.replace(s.schema, "RTDB_CANM_X_RXACTDIMMVAL,", "RTDB_CANM_S_RXRELAYINVERTREQ,"), "defined twice")

    def test_rtdb_size_not_last(self):
        self.assert_refused(lambda s: s.replace(s.schema, "    RTDB_SIZE\n", "    RTDB_SIZE,\n    RTDB_AFTER\n"), "RTDB_SIZE has to be the last")

    def test_enum_missing(self):
        self.assert_refused(lambda s: s.replace(s.schema, "} rtdb_id_t;", "} rtdb_id_x;"), "rtdb_id_t not found")

    def test_ids_that_do_not_fit_a_byte(self):
        def add_ids(s):
            ids = "".join("    RTDB_MANY_%d,\n" % i for i in range(260))
            sizes = "".join("constexpr uint32_t RTDB_MANY_%d_SIZE = 1;\n" % i for i in range(260))
            s.replace(s.schema, "\n    RTDB_SIZE\n", "\n" + ids + "    RTDB_SIZE\n")
            s.replace(s.schema, "} // namespace rtdb", sizes + "} // namespace rtdb")
        self.assert_refused(add_ids, "8 bit variable ID")

    def test_unknown_value_type(self):
        self.assert_refused(lambda s: s.replace(s.dmas, "    DMAS_TB,\n", "    DMAS_TB,\n    DMAS_TNEW,\n"), "DMAS_TNEW")

    def test_stream_time_with_unexpected_name(self):
        self.assert_refused(lambda s: s.replace(s.dmas, "DMAS_STREAM_10ms", "DMAS_FAST"), "DMAS_FAST")

    def test_missing_can_id_define(self):
        self.assert_refused(lambda s: s.replace(s.dmas, "#define DMAS_CAN_ID_RES_BASE", "#define DMAS_CAN_ID_OTHER_BASE"), "DMAS_CAN_ID_RES_BASE")

    def test_overlapping_can_ids(self):
        self.assert_refused(lambda s: s.replace(s.dmas, "#define DMAS_CAN_ID_RES_BASE                    ((tU32) 0x20)",
                                                "#define DMAS_CAN_ID_RES_BASE                    ((tU32) 0x14)"), "overlap")

    def test_status_that_does_not_fit_its_bits(self):
        self.assert_refused(lambda s: s.replace(s.dmas, "    DMAS_STATUS_INTERNAL_ERROR,", "    DMAS_STATUS_INTERNAL_ERROR = 16,"), "does not fit")

    def test_mask_that_is_not_a_run_of_ones(self):
        self.assert_refused(lambda s: s.replace(s.dmas, "DMAS_CMD_MODE_MASK_U8                   ((tU8) 0x07)",
                                                "DMAS_CMD_MODE_MASK_U8                   ((tU8) 0x05)"), "not a run of ones")

    def test_overlapping_command_fields(self):
        self.assert_refused(lambda s: s.replace(s.dmas, "DMAS_CMD_INTERVAL_SHIFT_U8              ((tU8) 3)",
                                                "DMAS_CMD_INTERVAL_SHIFT_U8              ((tU8) 2)"), "overlap")

    def test_changed_byte_layout(self):
        self.assert_refused(lambda s: s.replace(s.dmas, "DMAS_BYTE_VAR_ID = 1,", "DMAS_BYTE_VAR_ID = 2,"), "DMAS_BYTE_VAR_ID")

    def test_can_id_taken_by_another_message(self):
        self.assert_refused(lambda s: s.replace(s.dbc, "BO_ 48 Lux_Measurement:", "BO_ 33 Lux_Measurement:"),
                            "CAN ID 33 of DMAS is used by message Lux_Measurement")

    def test_dbc_without_nodes_cannot_be_extended(self):
        def remove_nodes_and_dmas(s):
            text = read(s.dbc).replace("\r\n", "\n")
            text = "\n".join(l for l in text.split("\n") if not l.startswith("BU_:") and "DMAS_" not in l)
            write(s.dbc, text)
        self.assert_refused(remove_nodes_and_dmas, "BU_")


if __name__ == "__main__":
    unittest.main()
