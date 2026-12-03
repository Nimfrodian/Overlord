#!/usr/bin/env python3
"""Regenerates the DMAS and Overlord error parts of other/CAN_database.dbc from the firmware sources.

Inputs (everything the host needs to talk to DMAS):
  include/rtdb_vars.h                    variable IDs and their number of elements
  lib/dmas/dmas.h                        DMAS types, modes, stream times, status codes, CAN IDs and frame layout
  components/rtdb/include/rtdb_types.h   quality values
  module headers and source files        diagnostic IDs and reporting sites

Only DMAS items of the DBC are replaced (value tables DMAS_*, messages DMAS_*, their comments, value descriptions and
value types); everything else in the file is kept as it is. The result does not depend on the previous DMAS content, so
running the script again changes nothing.

Usage:
  dbc_gen.py            update the DBC if it is stale
  dbc_gen.py --check    change nothing, exit code 1 if the DBC is stale

Exit codes: 0 ok, 1 stale (--check only), 2 the sources or the DBC could not be understood.
"""

import argparse
import difflib
import os
import re
import sys

REPO_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_SCHEMA = os.path.join(REPO_DIR, "include", "rtdb_vars.h")
DEFAULT_DMAS = os.path.join(REPO_DIR, "lib", "dmas", "dmas.h")
DEFAULT_RTDB_TYPES = os.path.join(REPO_DIR, "components", "rtdb", "include", "rtdb_types.h")
DEFAULT_DBC = os.path.join(REPO_DIR, "other", "CAN_database.dbc")
DEFAULT_ERRH = os.path.join(REPO_DIR, "lib", "errh", "errh.h")
DEFAULT_MODULES = os.path.join(REPO_DIR, "include", "mdll.h")
DEFAULT_RTDP = os.path.join(REPO_DIR, "lib", "rtdp", "rtdp.h")

INDEPENDENT_MESSAGE_ID = 3221225472  # Vector's container for signals that are not used in a message

# DMAS value type -> (DBC name suffix, bits, signed, float)
VALUE_TYPES = {
    "DMAS_TU8": ("tU8", 8, False, False),
    "DMAS_TU16": ("tU16", 16, False, False),
    "DMAS_TU32": ("tU32", 32, False, False),
    "DMAS_TS8": ("tS8", 8, True, False),
    "DMAS_TS16": ("tS16", 16, True, False),
    "DMAS_TS32": ("tS32", 32, True, False),
    "DMAS_TF32": ("tF32", 32, True, True),
    "DMAS_TB": ("tB", 1, False, False),
}


class SchemaError(Exception):
    """The sources or the DBC are not in a form this script understands."""


def read_file(path, normalize_newlines=True):
    try:
        with open(path, "r", encoding="latin-1", newline="") as f:
            text = f.read()
    except OSError as e:
        raise SchemaError("cannot read %s: %s" % (path, e))
    return text.replace("\r\n", "\n") if normalize_newlines else text


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.DOTALL)
    return re.sub(r"//[^\n]*", "", text)


def parse_int(token, where):
    token = token.strip()
    try:
        return int(token, 0)
    except ValueError:
        raise SchemaError("%s: '%s' is not an integer literal" % (where, token))


def parse_enum(text, type_name, source):
    """Returns [(enumerator, value)] of 'typedef enum { ... } type_name;'"""
    match = re.search(r"typedef\s+enum\s*\{(?P<body>[^{}]*)\}\s*" + re.escape(type_name) + r"\s*;", strip_comments(text))
    if not match:
        raise SchemaError("%s: enum %s not found" % (source, type_name))
    return parse_enumerators(match.group("body"), "%s: enum %s" % (source, type_name))


def parse_enumerators(body, where):
    items = []
    names = set()
    next_value = 0
    for part in body.split(","):
        part = part.strip()
        if not part:
            continue
        match = re.fullmatch(r"([A-Za-z_][A-Za-z0-9_]*)\s*(?:=\s*(.+))?", part, flags=re.DOTALL)
        if not match:
            raise SchemaError("%s: cannot parse enumerator '%s'" % (where, " ".join(part.split())))
        name, value = match.group(1), match.group(2)
        if name in names:
            raise SchemaError("%s: %s is defined twice" % (where, name))
        names.add(name)
        if value is not None:
            next_value = parse_int(value, where)
        items.append((name, next_value))
        next_value += 1
    if not items:
        raise SchemaError("%s: no enumerators" % where)
    return items


def parse_define(text, name, source):
    match = re.search(r"^[ \t]*#define[ \t]+" + re.escape(name) +
                      r"[ \t]+(?:\(\s*\(\s*[A-Za-z_]\w*\s*\)\s*|\(\s*)?(0x[0-9A-Fa-f]+|\d+)\s*\)?[ \t]*$",
                      strip_comments(text), flags=re.MULTILINE)
    if not match:
        raise SchemaError("%s: #define %s not found or not a number" % (source, name))
    return parse_int(match.group(1), "%s: %s" % (source, name))


def parse_anonymous_enum_value(text, name, source):
    for match in re.finditer(r"(?<![A-Za-z_0-9])enum\s*\{(?P<body>[^{}]*)\}\s*;", strip_comments(text)):
        for item_name, value in parse_enumerators(match.group("body"), "%s: anonymous enum" % source):
            if item_name == name:
                return value
    raise SchemaError("%s: enumerator %s not found" % (source, name))


def bit_field(mask, shift, where):
    """Width of a mask that is a run of ones, checked against the shift"""
    if mask == 0 or (mask + 1) & mask:
        raise SchemaError("%s: mask 0x%X is not a run of ones" % (where, mask))
    return mask.bit_length(), shift


class Model(object):
    pass


def load_model(schema_path, dmas_path, rtdb_types_path):
    model = Model()

    # variables
    schema_text = read_file(schema_path)
    ids = parse_enum(schema_text, "rtdb_id_t", schema_path)
    sizes = {}
    for match in re.finditer(r"constexpr\s+uint32_t\s+(RTDB_[A-Za-z0-9_]+)_SIZE\s*=\s*([^;]+);", strip_comments(schema_text)):
        name = match.group(1)
        if name in sizes:
            raise SchemaError("%s: size of %s is defined twice" % (schema_path, name))
        sizes[name] = parse_int(match.group(2), "%s: size of %s" % (schema_path, name))

    if ids[-1][0] != "RTDB_SIZE":
        raise SchemaError("%s: RTDB_SIZE has to be the last ID" % schema_path)
    variables = ids[:-1]
    for index, (name, value) in enumerate(variables):
        if value != index:
            raise SchemaError("%s: %s has value %d, IDs have to be consecutive from 0" % (schema_path, name, value))
        if name not in sizes:
            raise SchemaError("%s: %s has no 'constexpr uint32_t %s_SIZE = N;'" % (schema_path, name, name))
        if not 1 <= sizes[name] <= 65536:
            raise SchemaError("%s: size of %s (%d) does not fit the 16 bit element index" % (schema_path, name, sizes[name]))
    known = set(name for name, _ in variables)
    for name in sizes:
        if name not in known:
            raise SchemaError("%s: %s_SIZE does not belong to an ID" % (schema_path, name))
    if not variables or len(variables) > 256:
        raise SchemaError("%s: %d variables do not fit the 8 bit variable ID" % (schema_path, len(variables)))
    model.variables = [(name, value, sizes[name]) for name, value in variables]

    # DMAS
    dmas_text = read_file(dmas_path)
    model.modes = [item for item in parse_enum(dmas_text, "tDMAS_MODETYPE_E", dmas_path) if item[0] != "DMAS_NUM_OF_MODES"]
    model.types = [item for item in parse_enum(dmas_text, "tDMAS_VARTYPE_E", dmas_path) if item[0] != "DMAS_NUM_OF_TYPES"]
    model.stream_times = [item for item in parse_enum(dmas_text, "tDMAS_STREAMINGTIMETYPE_E", dmas_path)
                          if item[0] != "DMAS_NUM_OF_STREAMABLE_TIMES"]
    model.statuses = parse_enum(dmas_text, "tDMAS_STATUS_E", dmas_path)
    model.cmd_base = parse_define(dmas_text, "DMAS_CAN_ID_CMD_BASE", dmas_path)
    model.res_base = parse_define(dmas_text, "DMAS_CAN_ID_RES_BASE", dmas_path)

    for name, _ in model.types:
        if name not in VALUE_TYPES:
            raise SchemaError("%s: value type %s is not known to this script, add it to VALUE_TYPES" % (dmas_path, name))
    type_values = [value for _, value in model.types]
    if len(type_values) > 16 or min(type_values) < 0:
        raise SchemaError("%s: unusable DMAS value types" % dmas_path)
    for name, _ in model.stream_times:
        if not re.fullmatch(r"DMAS_STREAM_\d+ms", name):
            raise SchemaError("%s: stream time %s is not named DMAS_STREAM_<n>ms" % (dmas_path, name))

    # frame layout, the DBC signals are derived from it
    layout = {}
    for name in ("DMAS_CMD_MODE_MASK_U8", "DMAS_CMD_INTERVAL_MASK_U8", "DMAS_CMD_INTERVAL_SHIFT_U8", "DMAS_RES_STATUS_MASK_U8",
                 "DMAS_RES_QUALITY_MASK_U8", "DMAS_RES_QUALITY_SHIFT_U8", "DMAS_RES_OVERRIDDEN_FLAG_U8"):
        layout[name] = parse_define(dmas_text, name, dmas_path)
    expected_bytes = {"DMAS_BYTE_MODE_STATUS": 0, "DMAS_BYTE_VAR_ID": 1, "DMAS_BYTE_VAR_INDEX_LO": 2, "DMAS_BYTE_VAR_INDEX_HI": 3,
                      "DMAS_BYTE_PAYLOAD_0": 4}
    for name, expected in expected_bytes.items():
        if parse_anonymous_enum_value(dmas_text, name, dmas_path) != expected:
            raise SchemaError("%s: %s is not byte %d, this script has to be updated for the new frame layout" % (dmas_path, name, expected))

    model.mode_bits = bit_field(layout["DMAS_CMD_MODE_MASK_U8"], 0, "DMAS_CMD_MODE_MASK_U8")
    model.interval_bits = bit_field(layout["DMAS_CMD_INTERVAL_MASK_U8"], layout["DMAS_CMD_INTERVAL_SHIFT_U8"], "DMAS_CMD_INTERVAL_MASK_U8")
    model.status_bits = bit_field(layout["DMAS_RES_STATUS_MASK_U8"], 0, "DMAS_RES_STATUS_MASK_U8")
    model.quality_bits = bit_field(layout["DMAS_RES_QUALITY_MASK_U8"], layout["DMAS_RES_QUALITY_SHIFT_U8"], "DMAS_RES_QUALITY_MASK_U8")
    flag = layout["DMAS_RES_OVERRIDDEN_FLAG_U8"]
    if flag == 0 or flag & (flag - 1):
        raise SchemaError("%s: DMAS_RES_OVERRIDDEN_FLAG_U8 has to be a single bit" % dmas_path)
    model.overridden_bit = flag.bit_length() - 1

    def check_fits(items, bits):
        for name, value in items:
            if not 0 <= value < (1 << bits[0]):
                raise SchemaError("%s: %s (%d) does not fit the %d bits of the frame" % (dmas_path, name, value, bits[0]))

    check_fits(model.modes, model.mode_bits)
    check_fits(model.stream_times, model.interval_bits)
    check_fits(model.statuses, model.status_bits)

    # the bit fields of one byte must not overlap
    cmd_used = set()
    for width, start in (model.mode_bits, model.interval_bits):
        bits = set(range(start, start + width))
        if cmd_used & bits:
            raise SchemaError("%s: mode and stream time overlap in the command frame" % dmas_path)
        cmd_used |= bits
    res_used = set()
    for width, start in (model.status_bits, model.quality_bits, (1, model.overridden_bit)):
        bits = set(range(start, start + width))
        if res_used & bits or max(bits) > 7:
            raise SchemaError("%s: response status, quality and override flag overlap or leave the first byte" % dmas_path)
        res_used |= bits

    # quality
    model.qualities = parse_enum(read_file(rtdb_types_path), "rtdb_quality_t", rtdb_types_path)
    check_fits(model.qualities, model.quality_bits)

    # CAN IDs
    cmd_ids = set(model.cmd_base + value for _, value in model.types)
    res_ids = set(model.res_base + value for _, value in model.types)
    if cmd_ids & res_ids:
        raise SchemaError("%s: command and response CAN IDs overlap" % dmas_path)
    if max(cmd_ids | res_ids) > 0x7FF:
        raise SchemaError("%s: CAN IDs do not fit 11 bits" % dmas_path)
    return model


# ---------------------------------------------------------------------------------------------------------------------
# DBC text


def value_pairs(items):
    """Value descriptions the way DBC files list them: highest value first"""
    return " ".join('%d "%s"' % (value, description) for value, description in sorted(items, key=lambda item: -item[0]))


def id_description(name, size):
    return name if size == 1 else "%s [%d elements]" % (name, size)


def signal_range(bits, signed, is_float):
    if is_float:
        return "-3.4E+038", "3.4E+038"
    if signed:
        return str(-(1 << (bits - 1))), str((1 << (bits - 1)) - 1)
    return "0", str((1 << bits) - 1)


def signal(name, start, bits, signed=False, is_float=False):
    low, high = signal_range(bits, signed, is_float)
    return ' SG_ %s : %d|%d@1%s (1,0) [%s|%s] "" Vector__XXX' % (name, start, bits, "-" if signed else "+", low, high)


class Generated(object):
    def __init__(self):
        self.val_tables = []
        self.messages = []
        self.comments = []
        self.values = []
        self.value_types = []
        self.ids = set()


def generate_items(model):
    out = Generated()

    modes = [(value, name) for name, value in model.modes]
    times = [(value, "stream %sms" % re.fullmatch(r"DMAS_STREAM_(\d+)ms", name).group(1)) for name, value in model.stream_times]
    types = [(value, name) for name, value in model.types]
    statuses = [(value, name) for name, value in model.statuses]
    qualities = [(value, name.replace("RTDB_QUALITY_", "")) for name, value in model.qualities]
    var_ids = [(value, id_description(name, size)) for name, value, size in model.variables]

    out.val_tables = [
        "VAL_TABLE_ DMAS_VAR_ID_TABLE %s ;" % value_pairs(var_ids),
        "VAL_TABLE_ DMAS_STATUS_TABLE %s ;" % value_pairs(statuses),
        "VAL_TABLE_ DMAS_QUALITY_TABLE %s ;" % value_pairs(qualities),
        "VAL_TABLE_ DMAS_TIME_TABLE %s ;" % value_pairs(times),
        "VAL_TABLE_ DMAS_MODE_TABLE %s ;" % value_pairs(modes),
        "VAL_TABLE_ DMAS_VAR_TYPE_TABLE %s ;" % value_pairs(types),
    ]

    messages = []  # (id, [lines])
    for type_name, type_value in model.types:
        suffix, bits, signed, is_float = VALUE_TYPES[type_name]
        cmd_id = model.cmd_base + type_value
        res_id = model.res_base + type_value
        out.ids.update((cmd_id, res_id))

        cmd_signals = [
            signal("DMAS_payload_" + suffix, 32, bits, signed, is_float),
            signal("DMAS_var_index", 16, 16),
            signal("DMAS_var_id", 8, 8),
            signal("DMAS_stream_time", model.interval_bits[1], model.interval_bits[0]),
            signal("DMAS_cmd_mode", 0, model.mode_bits[0]),
        ]
        res_signals = [
            signal("DMAS_value_" + suffix, 32, bits, signed, is_float),
            signal("DMAS_var_index", 16, 16),
            signal("DMAS_var_id", 8, 8),
            signal("DMAS_res_overridden", model.overridden_bit, 1),
            signal("DMAS_res_quality", model.quality_bits[1], model.quality_bits[0]),
            signal("DMAS_res_status", 0, model.status_bits[0]),
        ]
        messages.append((res_id, ["BO_ %d DMAS_res_msg_%s: 8 Vector__XXX" % (res_id, suffix)] + res_signals))
        messages.append((cmd_id, ["BO_ %d DMAS_cmd_msg_%s: 8 Vector__XXX" % (cmd_id, suffix)] + cmd_signals))

        out.comments.append('CM_ BO_ %d "Direct Memory Access Server command message for %s values";' % (cmd_id, suffix))
        out.comments.append('CM_ SG_ %d DMAS_var_id "Variable ID as defined in rtdb_vars.h";' % cmd_id)
        out.comments.append('CM_ SG_ %d DMAS_var_index "Element index of the variable, 0 for variables that are not arrays";' % cmd_id)
        out.comments.append('CM_ SG_ %d DMAS_stream_time "Streaming interval, used by DMAS_MODE_READ_REQ";' % cmd_id)
        out.comments.append('CM_ BO_ %d "Direct Memory Access Server response message for %s values";' % (res_id, suffix))
        out.comments.append('CM_ SG_ %d DMAS_var_id "Variable ID as defined in rtdb_vars.h";' % res_id)
        out.comments.append('CM_ SG_ %d DMAS_var_index "Element index of the variable, 0 for variables that are not arrays";' % res_id)
        out.comments.append('CM_ SG_ %d DMAS_res_status "Result of the command, streamed values have status OK";' % res_id)

        out.values.append("VAL_ %d DMAS_var_id %s ;" % (cmd_id, value_pairs(var_ids)))
        out.values.append("VAL_ %d DMAS_stream_time %s ;" % (cmd_id, value_pairs(times)))
        out.values.append("VAL_ %d DMAS_cmd_mode %s ;" % (cmd_id, value_pairs(modes)))
        out.values.append("VAL_ %d DMAS_var_id %s ;" % (res_id, value_pairs(var_ids)))
        out.values.append("VAL_ %d DMAS_res_status %s ;" % (res_id, value_pairs(statuses)))
        out.values.append("VAL_ %d DMAS_res_quality %s ;" % (res_id, value_pairs(qualities)))

        if is_float:
            out.value_types.append("SIG_VALTYPE_ %d DMAS_payload_%s : 1;" % (cmd_id, suffix))
            out.value_types.append("SIG_VALTYPE_ %d DMAS_value_%s : 1;" % (res_id, suffix))

    for _, lines in sorted(messages, key=lambda message: -message[0]):
        out.messages.extend(lines)
        out.messages.append("")
    return out


def old_dmas_ids(lines):
    ids = set()
    for line in lines:
        match = re.match(r"BO_ (\d+) DMAS_\w*:", line)
        if match:
            ids.add(int(match.group(1)))
    return ids


def update_dbc(dbc_text, model):
    """Returns the DBC with the DMAS items replaced by the ones of the model"""
    lines = dbc_text.replace("\r\n", "\n").split("\n")
    new = generate_items(model)
    dmas_ids = new.ids | old_dmas_ids(lines)

    # a DMAS message must not take the ID of another message
    for line in lines:
        match = re.match(r"BO_ (\d+) (\w+):", line)
        if match and int(match.group(1)) in new.ids and not match.group(2).startswith("DMAS_"):
            raise SchemaError("CAN ID %s of DMAS is used by message %s of the DBC" % (match.group(1), match.group(2)))

    # remove the DMAS items and remember where the first one of each kind was
    kept = []
    anchors = {}

    def mark(kind):
        anchors.setdefault(kind, len(kept))

    in_message = None   # None, "dmas", "independent" or "other": the message whose signal lines come next
    for line in lines:
        message = re.match(r"BO_ (\d+) (\w*):", line)
        if message:
            if message.group(2).startswith("DMAS_"):
                in_message = "dmas"
                mark("messages")
                continue
            in_message = "independent" if int(message.group(1)) == INDEPENDENT_MESSAGE_ID else "other"
        elif in_message and re.match(r"[ \t]+SG_ ", line):
            if in_message == "dmas":
                continue
            if in_message == "independent" and re.match(r"[ \t]+SG_ DMAS_", line):
                continue
        else:
            if in_message == "dmas" and line.strip() == "":
                in_message = None
                continue    # the blank line that ends a DMAS message
            in_message = None

            if re.match(r"VAL_TABLE_ DMAS_", line):
                mark("val_tables")
                continue
            comment = re.match(r"CM_ (?:BO_|SG_) (\d+) ", line)
            if comment and int(comment.group(1)) in dmas_ids:
                mark("comments")
                continue
            if re.match(r"VAL_ (\d+) DMAS_", line):
                mark("values")
                continue
            if re.match(r"SIG_VALTYPE_ \d+ DMAS_", line):
                mark("value_types")
                continue
        kept.append(line)

    # where items go that the DBC does not have yet
    def find(pattern, default=None):
        for index, line in enumerate(kept):
            if re.match(pattern, line):
                return index
        return default

    if "val_tables" not in anchors:
        bu = find(r"BU_:")
        if bu is None:
            raise SchemaError("the DBC has no BU_ line")
        anchors["val_tables"] = bu + 1
    if "messages" not in anchors:
        independent = find(r"BO_ %d " % INDEPENDENT_MESSAGE_ID)
        first = find(r"BO_ \d+ ")
        if independent is not None:
            end = independent + 1
            while end < len(kept) and re.match(r"[ \t]+SG_ ", kept[end]):
                end += 1
            anchors["messages"] = end + 1 if end < len(kept) and kept[end].strip() == "" else end
        else:
            anchors["messages"] = first if first is not None else len(kept)
    if "comments" not in anchors:
        anchors["comments"] = find(r"BA_DEF_ ", len(kept))
    if "values" not in anchors:
        anchors["values"] = find(r"SIG_VALTYPE_ ", len(kept))
    if "value_types" not in anchors:
        anchors["value_types"] = len(kept)

    blocks = {"val_tables": new.val_tables, "messages": new.messages, "comments": new.comments, "values": new.values,
              "value_types": new.value_types}
    order = ["val_tables", "messages", "comments", "values", "value_types"]
    result = list(kept)
    # insert from the back so that the anchors in front stay valid, items with the same anchor keep their order
    for kind in sorted(order, key=lambda k: (-anchors[k], -order.index(k))):
        result[anchors[kind]:anchors[kind]] = blocks[kind]

    text = "\n".join(result)
    if text and not text.endswith("\n"):
        text += "\n"
    return text


def with_line_endings(text, like):
    """Line endings of 'like' for the text. The DBC is checked out with CRLF on Windows and with LF elsewhere."""
    if "\r\n" in like:
        return text.replace("\n", "\r\n")
    return text


def report_calls(text, source):
    """Find report calls with balanced parentheses while preserving source line numbers."""
    def blank_comment(match):
        return "".join("\n" if c == "\n" else " " for c in match.group())

    text = re.sub(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|/\*.*?\*/|//[^\n]*',
                  blank_comment, text, flags=re.DOTALL)
    for match in re.finditer(r"\berrh_reportError\s*\(", text):
        if re.search(r"\bvoid\s+$", text[max(0, match.start() - 15):match.start()]):
            continue
        depth, start, args = 1, match.end(), []
        for pos in range(start, len(text)):
            char = text[pos]
            if char == "(":
                depth += 1
            elif char == ")":
                depth -= 1
                if depth == 0:
                    args.append(text[start:pos].strip())
                    break
            elif char == "," and depth == 1:
                args.append(text[start:pos].strip())
                start = pos + 1
        else:
            raise SchemaError("%s: unclosed errh_reportError call" % source)
        if len(args) != 5:
            raise SchemaError("%s: errh_reportError must have five arguments" % source)
        yield args, text.count("\n", 0, match.start()) + 1


def load_error_model(root=REPO_DIR):
    errh_path = os.path.join(root, "lib", "errh", "errh.h")
    modules_path = os.path.join(root, "include", "mdll.h")
    rtdp_path = os.path.join(root, "lib", "rtdp", "rtdp.h")
    types_path = os.path.join(root, "components", "rtdb", "include", "rtdb_types.h")
    module_text = read_file(modules_path)
    module_match = re.search(r"enum\s+moduleList\s*\{([^{}]*)\}\s*;", strip_comments(module_text))
    if not module_match:
        raise SchemaError("%s: moduleList not found" % modules_path)
    modules = dict(parse_enumerators(module_match.group(1), modules_path))
    if len(set(modules.values())) != len(modules) or any(v < 0 or v > 255 for v in modules.values()):
        raise SchemaError("module IDs must be unique and fit 8 bits")

    definitions = {}
    values = {}
    seen_names = set()
    for folder in ("include", "lib", "src"):
        for directory, subdirectories, filenames in os.walk(os.path.join(root, folder)):
            subdirectories.sort()
            for filename in sorted(filenames):
                if not filename.endswith(".h"):
                    continue
                path = os.path.join(directory, filename)
                text = read_file(path)
                declared = re.findall(r"^#define\s+(ERRID_[A-Z0-9_]+)\b", text, re.MULTILINE)
                parsed = []
                for match in re.finditer(r"^#define\s+(ERRID_([A-Z]+)_[A-Z0-9_]+)\s+(\d+)(?:\s*//\s*(.*))?$", text, re.MULTILINE):
                    name, module, value, description = match.group(1), match.group(2), int(match.group(3)), match.group(4)
                    parsed.append(name)
                    if name in seen_names:
                        raise SchemaError("%s: duplicate error ID %s" % (path, name))
                    seen_names.add(name)
                    if name == "ERRID_RTDB_LIBRARY_BASE":
                        continue
                    key = (module, value)
                    if key in values or "MODULE_" + module not in modules or not 0 < value <= 65535:
                        raise SchemaError("%s: duplicate or invalid error ID %s (%d)" % (path, name, value))
                    if not description:
                        raise SchemaError("%s: missing description for %s" % (path, name))
                    definitions[name] = (module, value, description)
                    values[key] = name
                if sorted(declared) != sorted(parsed):
                    raise SchemaError("%s: every error ID must be an explicit decimal definition" % path)

    sites = {}
    library_site = None
    for folder in ("src", "lib"):
        for directory, _, filenames in os.walk(os.path.join(root, folder)):
            for filename in sorted(filenames):
                if not filename.endswith(".cpp"):
                    continue
                path = os.path.join(directory, filename)
                relative = os.path.relpath(path, root).replace("\\", "/")
                for args, line in report_calls(read_file(path), relative):
                    if not args[1].startswith("MODULE_") or args[1] not in modules:
                        raise SchemaError("%s:%d: unknown module %s" % (relative, line, args[1]))
                    module = args[1][len("MODULE_"):]
                    names = re.findall(r"\bERRID_[A-Z0-9_]+\b", args[4])
                    if not names:
                        if relative == "lib/rtdp/rtdp.cpp" and module == "RTDB" and args[4] == "errorId_U32":
                            if library_site is not None:
                                raise SchemaError("RTDB library report site is duplicated")
                            library_site = "%s:%d" % (relative, line)
                            continue
                        raise SchemaError("%s:%d: error ID must be a registered ERRID constant" % (relative, line))
                    if not (re.fullmatch(r"ERRID_[A-Z0-9_]+", args[4]) or
                            (len(names) == 2 and re.fullmatch(
                                r"[^?:]+\?\s*ERRID_[A-Z0-9_]+\s*:\s*ERRID_[A-Z0-9_]+", args[4]))):
                        raise SchemaError("%s:%d: unsupported error ID expression" % (relative, line))
                    for name in names:
                        if name not in definitions or definitions[name][0] != module or name in sites:
                            raise SchemaError("%s:%d: unknown, reused or wrong-module ID %s" % (relative, line, name))
                        sites[name] = "%s:%d" % (relative, line)

    errh_source_path = os.path.join(root, "lib", "errh", "errh.cpp")
    errh_source = read_file(errh_source_path)
    for synthetic in ("ERRID_ERRH_CAN_QUEUE_OVERFLOW", "ERRID_ERRH_CAN_INVALID_EVENT"):
        match = re.search(r"Event_str\s*=\s*\{MODULE_ERRH,\s*ERRH_WARNING,\s*" + synthetic, errh_source)
        if not match:
            raise SchemaError("CAN diagnostic reporting site not found: %s" % synthetic)
        sites[synthetic] = "lib/errh/errh.cpp:%d" % (errh_source.count("\n", 0, match.start()) + 1)
    missing = set(definitions) - set(sites)
    if missing:
        raise SchemaError("error IDs without a reporting site: %s" % ", ".join(sorted(missing)))
    if library_site is None:
        raise SchemaError("RTDB library report site not found")
    library_source = read_file(os.path.join(root, "lib", "rtdp", "rtdp.cpp"))
    formula = ("const tU32 errorId_U32 = ERRID_RTDB_LIBRARY_BASE + "
               "(apiId_U32 - RTDP_API_RTDB_UNKNOWN_U32) * RTDP_DIAG_ERROR_STRIDE_U32 + Error_E;")
    if formula not in " ".join(library_source.split()):
        raise SchemaError("RTDB diagnostic mapping does not match the generator")

    grouped = {name: [] for name in modules}
    for name, (module, value, description) in definitions.items():
        grouped["MODULE_" + module].append((value, "%s %s %s" % (name, description, sites[name])))

    rtdp_text = read_file(rtdp_path)
    apis = []
    for name in re.findall(r"^#define\s+(RTDP_API_RTDB_[A-Z0-9_]+)\b", rtdp_text, re.MULTILINE):
        apis.append((name, parse_define(rtdp_text, name, rtdp_path)))
    api_base = parse_define(rtdp_text, "RTDP_API_RTDB_UNKNOWN_U32", rtdp_path)
    stride = parse_define(rtdp_text, "RTDP_DIAG_ERROR_STRIDE_U32", rtdp_path)
    base = parse_define(rtdp_text, "ERRID_RTDB_LIBRARY_BASE", rtdp_path)
    errors = parse_enum(read_file(types_path), "rtdb_error_t", types_path)
    if not apis or len(set(v for _, v in apis)) != len(apis) or any(v < api_base for _, v in apis):
        raise SchemaError("invalid RTDB diagnostic API IDs")
    if len(set(v for _, v in errors)) != len(errors) or any(v < 0 or v >= stride for _, v in errors):
        raise SchemaError("RTDB errors do not fit the diagnostic stride")
    for api_name, api_value in apis:
        for error_name, error_value in errors:
            value = base + (api_value - api_base) * stride + error_value
            if value > 65535 or ("RTDB", value) in values:
                raise SchemaError("RTDB diagnostic error IDs overlap or exceed 16 bits")
            values[("RTDB", value)] = error_name
            grouped["MODULE_RTDB"].append((value, "%s %s %s" % (api_name, error_name, library_site)))

    severity = parse_enum(read_file(errh_path), "tERRH_ERRORTYPE_E", errh_path)
    severity = [(value, name) for name, value in severity if name not in ("ERRH_ERRORTYPE_UNDEF", "ERRH_COUNT")]
    can_id = parse_define(read_file(errh_path), "ERRH_CAN_ID_U32", errh_path)
    if can_id > 0x7FF or any(v < 0 or v > 255 for v, _ in severity):
        raise SchemaError("CAN error ID or severity does not fit the frame")
    return can_id, modules, grouped, severity


def update_error_dbc(dbc_text, model):
    can_id, modules, grouped, severity = model
    lines = dbc_text.replace("\r\n", "\n").split("\n")
    old_ids = set()
    for line in lines:
        match = re.match(r"BO_ (\d+) (\w+):", line)
        if match:
            value, name = int(match.group(1)), match.group(2)
            if name == "Overlord_Error":
                old_ids.add(value)
            elif value == can_id:
                raise SchemaError("CAN ID %d of Overlord_Error is used by %s" % (can_id, name))
    owned_ids = old_ids | {can_id}
    kept = []
    in_error = False
    for line in lines:
        message = re.match(r"BO_ (\d+) (\w+):", line)
        if message:
            in_error = message.group(2) == "Overlord_Error"
            if in_error:
                continue
        elif in_error and (re.match(r"[ \t]+SG_ ", line) or not line.strip()):
            continue
        else:
            in_error = False
        value = re.match(r"VAL_ (\d+) ERRH_", line)
        comment = re.match(r"CM_ (?:BO_|SG_) (\d+) ", line)
        if (value and int(value.group(1)) in owned_ids) or (comment and int(comment.group(1)) in owned_ids):
            continue
        kept.append(line)

    message = [
        "BO_ %d Overlord_Error: 8 RoomController" % can_id,
        ' SG_ ERRH_module M : 0|8@1+ (1,0) [0|255] "" Vector__XXX',
        signal("ERRH_severity", 8, 8),
        signal("ERRH_instance", 32, 32),
    ]
    descriptions = [
        "VAL_ %d ERRH_module %s ;" % (can_id, value_pairs([(v, k) for k, v in modules.items()])),
        "VAL_ %d ERRH_severity %s ;" % (can_id, value_pairs(severity)),
    ]
    for name, module_id in sorted(modules.items(), key=lambda item: item[1]):
        if not grouped[name]:
            continue
        signal_name = "ERRH_error_" + name[len("MODULE_"):]
        message.append(' SG_ %s m%d : 16|16@1+ (1,0) [0|65535] "" Vector__XXX' % (signal_name, module_id))
        descriptions.append("VAL_ %d %s %s ;" % (can_id, signal_name, value_pairs(grouped[name])))
    message.append("")
    insertion = next((i for i, line in enumerate(kept) if re.match(r"BO_ \d+ ", line)), len(kept))
    kept[insertion:insertion] = message
    insertion = next((i for i, line in enumerate(kept) if line.startswith("SIG_VALTYPE_ ")), len(kept))
    kept[insertion:insertion] = descriptions
    return "\n".join(kept)


def run(args):
    model = load_model(args.schema, args.dmas, args.rtdb_types)
    current = read_file(args.dbc, normalize_newlines=False)
    generated = with_line_endings(update_error_dbc(update_dbc(current, model), load_error_model()), current)

    if generated == current:
        print("%s is up to date" % os.path.relpath(args.dbc, REPO_DIR))
        return 0

    if args.check:
        diff = difflib.unified_diff(current.replace("\r\n", "\n").split("\n"), generated.replace("\r\n", "\n").split("\n"),
                                    "current", "generated", lineterm="", n=0)
        for number, line in enumerate(diff):
            if number >= 20:
                print("...")
                break
            print(line[:160])
        print("%s is stale, run scripts/dbc_gen.py to update it" % os.path.relpath(args.dbc, REPO_DIR))
        return 1

    with open(args.dbc, "w", encoding="latin-1", newline="") as f:
        f.write(generated)
    print("%s updated" % os.path.relpath(args.dbc, REPO_DIR))
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--check", action="store_true", help="do not change the DBC, exit with 1 if it is stale")
    parser.add_argument("--schema", default=DEFAULT_SCHEMA, help="rtdb_vars.h")
    parser.add_argument("--dmas", default=DEFAULT_DMAS, help="dmas.h")
    parser.add_argument("--rtdb-types", default=DEFAULT_RTDB_TYPES, help="rtdb_types.h")
    parser.add_argument("--dbc", default=DEFAULT_DBC, help="CAN_database.dbc")
    args = parser.parse_args(argv)
    try:
        return run(args)
    except SchemaError as e:
        print("dbc_gen.py: %s" % e, file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
