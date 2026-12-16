#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Convert hierarchical FMEA workbooks (template like samples/fmea-obfuscate.xlsx)
into importable snapshots:

  - structure:  *_module_tree.json
  - mission:    *_mission_profile.json  (roots+nodes) + *_phases.json
  - phase RBD:  phaseRBD/phase-<code>_<rootUuid>.json  (full series topology)
  - FMEA:       *_fmea.json  (failure modes bound to taskPhase / phaseId)

Template (from fmea-obfuscate.xlsx):
  - Sheet 0 title = system; other sheets = assembly subjects
  - Col G = 任务阶段 (may list multiple, split by / 、 , ;)
  - Phase codes are assigned by first-seen order: P001, P002, ...
  - Each composition node collects the phases it appears in (via G)
  - Each failure mode is emitted once per participating phase

Usage:
  python excel_fmea_to_snapshots.py <表头或样例.xlsx> -o <out_dir>

权威路径：ReliabilityLab/algorithm/python/fmea/（勿在 src/scripts 维护第二份实现）。
callJson 入口：run_convert(payload) -> dict
"""

from __future__ import annotations

import argparse
import json
import re
import sys
import uuid
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from datetime import datetime, timezone
from difflib import SequenceMatcher
from pathlib import Path
from typing import Any

try:
    from openpyxl import load_workbook
    from openpyxl.utils import range_boundaries
    _HAS_OPENPYXL = True
except ImportError:  # pragma: no cover
    load_workbook = None  # type: ignore[assignment,misc]
    range_boundaries = None  # type: ignore[assignment,misc]
    _HAS_OPENPYXL = False
    print(
        "Missing dependency: openpyxl. Install with: pip install openpyxl",
        file=sys.stderr,
    )

_UUID_NS = uuid.UUID("a8e0c3f2-4b1d-4e9a-9c7f-1d2e3f4a5b6c")

COL = {
    # Real headers from samples/表头.xlsx (rows 4-5):
    # A编码 B产品 C功能 | D:E故障模式(编码/模式) | F故障原因 | G任务阶段
    # H:K故障影响(局部/高一层次/最终) | L严酷度 | M发生度 | N风险指数
    # O:P故障检测方法 | Q设计改进 | R使用补偿 | S备注
    "module_code": 1,
    "name": 2,
    "function": 3,
    "failure_mode_code": 4,
    "failure_mode": 5,
    "failure_cause": 6,
    "phase_task": 7,
    "local_effect": 8,
    "higher_effect": 9,
    "final_effect": 11,
    "severity": 12,
    "occurrence": 13,
    "rpn": 14,
    "detection_method": 15,
    "design_measure": 17,
    "compensation": 18,
    "remark": 19,
}

_ROMAN = {"I": 1, "II": 2, "III": 3, "IV": 4, "V": 5}
_OCC_LETTER = {chr(ord("A") + i): i + 1 for i in range(26)}
# 军工危险可能性 A–E × 严酷度 I–IV → 风险指数（与 C++ FmeaMilitaryRisk::defaultRiskIndex 一致）
_MIL_RISK_INDEX = (
    (1, 3, 7, 13),
    (2, 5, 9, 16),
    (4, 6, 11, 18),
    (8, 10, 14, 19),
    (12, 15, 17, 20),
)
# Split compound phase cells: "A/B", "A、B", "A，B", "A;B", "A及B"
_PHASE_SPLIT_RE = re.compile(r"[/／、,，;；+＋|&]|及(?!时)")

# Plaintext synonyms → canonical label (sample mission has 5 stages).
_PHASE_SYNONYMS = {
    "开伞": "开伞",
    "开伞阶段": "开伞",
    "复飞": "复飞",
    "复飞阶段": "复飞",
    "抛撒": "抛撒",
    "抛撒阶段": "抛撒",
    "挂机": "挂机",
    "挂机飞行": "挂机",
    "挂飞": "挂机",
    "挂飞阶段": "挂机",
    "自主飞行": "自主飞行",
    "自由飞行": "自主飞行",
}

# Default: align G-column variants into these 5 mission stages.
DEFAULT_PHASE_COUNT = 5
DEFAULT_CANONICAL_PHASES = ["挂机", "自主飞行", "抛撒", "开伞", "复飞"]


def _norm(value: Any) -> str:
    if value is None:
        return ""
    return str(value).strip()


def _code_key(value: Any) -> str:
    if value is None:
        return ""
    if isinstance(value, float) and value.is_integer():
        return str(int(value))
    if isinstance(value, int):
        return str(value)
    s = str(value).strip()
    if re.fullmatch(r"\d+\.0", s):
        return s[:-2]
    return s


def module_uuid(code: str) -> str:
    return uuid.uuid5(_UUID_NS, f"relab:module:{code}").hex


def name_uuid(name: str) -> str:
    return uuid.uuid5(_UUID_NS, f"relab:module-name:{name}").hex


def mission_uuid(system_name: str) -> str:
    return "mission-" + uuid.uuid5(_UUID_NS, f"relab:mission:{system_name}").hex[:16]


def phase_node_uuid(task_id: str) -> str:
    return uuid.uuid5(_UUID_NS, f"relab:phase:{task_id}").hex


def fm_id(owner_code: str, mode_code: str, mode_text: str, phase_code: str = "") -> str:
    raw = f"relab:fm:{owner_code}:{mode_code}:{mode_text}:{phase_code}"
    return "fm-" + uuid.uuid5(_UUID_NS, raw).hex[:16]


def fc_id(parent_fm: str, cause: str, index: int) -> str:
    raw = f"relab:fc:{parent_fm}:{index}:{cause}"
    return "fc-" + uuid.uuid5(_UUID_NS, raw).hex[:16]


def split_phase_names(text: str) -> list[str]:
    """Split G-column text into atomic phase names (order preserved, de-duped)."""
    text = _norm(text)
    if not text:
        return []
    parts = [p.strip() for p in _PHASE_SPLIT_RE.split(text) if p and p.strip()]
    seen: set[str] = set()
    out: list[str] = []
    for p in parts or [text]:
        if p not in seen:
            seen.add(p)
            out.append(p)
    return out


def _strip_phase_suffix(name: str) -> str:
    s = _norm(name)
    for suf in ("阶段", "蔤媣"):
        if len(s) > len(suf) and s.endswith(suf):
            s = s[: -len(suf)]
    return s


def _normalize_phase_label(name: str) -> str:
    """Apply synonym table + strip generic '阶段' suffix for matching."""
    s = _norm(name)
    if s in _PHASE_SYNONYMS:
        return _PHASE_SYNONYMS[s]
    stripped = _strip_phase_suffix(s)
    if stripped in _PHASE_SYNONYMS:
        return _PHASE_SYNONYMS[stripped]
    if s.endswith("阶段") and stripped:
        return stripped
    return s


def _phase_similarity(a: str, b: str) -> float:
    if a == b:
        return 1.0
    na, nb = _normalize_phase_label(a), _normalize_phase_label(b)
    if na == nb:
        return 0.99
    sa, sb = _strip_phase_suffix(na), _strip_phase_suffix(nb)
    if sa == sb:
        return 0.98
    if sa and sb and (sa in sb or sb in sa):
        return 0.92
    ratio = SequenceMatcher(None, sa, sb).ratio()
    ja, jb = set(sa), set(sb)
    jacc = len(ja & jb) / max(1, len(ja | jb))
    # Shared trailing '阶段' alone must not dominate.
    return max(ratio, jacc * 0.85)


def align_phase_names(
    raw_counts: dict[str, int],
    *,
    target_count: int = DEFAULT_PHASE_COUNT,
    canonical: list[str] | None = None,
) -> tuple[dict[str, str], list[str]]:
    """
    Fuzzy-align atomic G-column labels into `target_count` canonical phases.

    Strategy:
      1) Synonym / suffix normalize (开伞阶段→开伞, …)
      2) Seed centers = top-N labels by frequency (keeps major obfuscated stages distinct)
      3) Assign leftovers to nearest center by string similarity
      4) High-confidence merges (sim>=0.72), then force-merge rarest until N
      5) Prefer a provided canonical name as cluster label when present in the cluster

    Returns:
      mapping: raw_atomic -> canonical_name
      order: canonical names (canonical order if provided, else by frequency)
    """
    if target_count <= 0:
        raise ValueError("target_count must be >= 1")

    norm_counts: dict[str, int] = defaultdict(int)
    raw_to_norm: dict[str, str] = {}
    for raw, cnt in raw_counts.items():
        norm = _normalize_phase_label(raw)
        raw_to_norm[raw] = norm
        norm_counts[norm] += cnt

    canon = [_normalize_phase_label(c) for c in (canonical or []) if _norm(c)]
    if not canon and target_count == DEFAULT_PHASE_COUNT:
        canon = list(DEFAULT_CANONICAL_PHASES)
    canon_set = set(canon)

    # Seed: top-frequency labels (ensure canonical labels with evidence are eligible)
    ranked = sorted(norm_counts.keys(), key=lambda n: (-norm_counts[n], n))
    seeds: list[str] = []
    for n in ranked:
        if len(seeds) >= target_count:
            break
        seeds.append(n)
    # If fewer unique labels than target, just use all
    clusters: list[set[str]] = [{s} for s in seeds] or [set(ranked[:1])]

    def cluster_weight(cl: set[str]) -> int:
        return sum(norm_counts.get(n, 0) for n in cl)

    def best_cluster_for(name: str) -> tuple[int, float]:
        best_i, best_s = 0, -1.0
        for i, cl in enumerate(clusters):
            s = max(_phase_similarity(name, m) for m in cl)
            if s > best_s:
                best_i, best_s = i, s
        return best_i, best_s

    assigned = {n for cl in clusters for n in cl}
    for name in ranked:
        if name in assigned:
            continue
        i, score = best_cluster_for(name)
        if score >= 0.55:
            clusters[i].add(name)
            assigned.add(name)
        else:
            clusters.append({name})
            assigned.add(name)

    def pair_sim(i: int, j: int) -> float:
        return max(_phase_similarity(a, b) for a in clusters[i] for b in clusters[j])

    # High-confidence merges
    changed = True
    while changed and len(clusters) > 1:
        changed = False
        best = (-1.0, -1, -1)
        for i in range(len(clusters)):
            for j in range(i + 1, len(clusters)):
                s = pair_sim(i, j)
                if s >= 0.72 and s > best[0]:
                    best = (s, i, j)
        if best[1] >= 0:
            i, j = best[1], best[2]
            clusters[i] = clusters[i] | clusters[j]
            del clusters[j]
            changed = True

    # Force down to target_count:
    # - if some pair is reasonably similar (>=0.40), merge the best such pair
    # - otherwise merge the lightest cluster into the heaviest (avoid weak false synonyms)
    while len(clusters) > target_count:
        best = (-1.0, -1, -1)
        for i in range(len(clusters)):
            for j in range(i + 1, len(clusters)):
                s = pair_sim(i, j)
                if s > best[0]:
                    best = (s, i, j)
        if best[0] >= 0.40 and best[1] >= 0:
            i, j = best[1], best[2]
            clusters[i] = clusters[i] | clusters[j]
            del clusters[j]
            continue
        light_i = min(range(len(clusters)), key=lambda i: (cluster_weight(clusters[i]), i))
        heavy_i = max(range(len(clusters)), key=lambda i: (cluster_weight(clusters[i]), i))
        if light_i == heavy_i:
            break
        a, b = sorted((light_i, heavy_i))
        clusters[a] = clusters[a] | clusters[b]
        del clusters[b]

    # Representatives: highest-frequency member; promote a canonical label only when
    # it is a strong member of the cluster (not a rare false merge).
    cluster_weights: list[tuple[int, str, set[str]]] = []
    norm_to_repr: dict[str, str] = {}
    for cl in clusters:
        w = cluster_weight(cl)
        rep = max(cl, key=lambda n: (norm_counts.get(n, 0), n))
        in_canon = [n for n in cl if n in canon_set]
        if in_canon:
            best_c = max(in_canon, key=lambda n: (norm_counts.get(n, 0), n))
            c_w = norm_counts.get(best_c, 0)
            if c_w >= max(1, int(0.25 * w)) or _phase_similarity(rep, best_c) >= 0.72:
                rep = best_c
        for n in cl:
            norm_to_repr[n] = rep
        cluster_weights.append((w, rep, cl))

    if canon:
        # Order by canonical list when representative is canonical; else by frequency after
        def order_key(item: tuple[int, str, set[str]]):
            w, rep, _cl = item
            if rep in canon:
                return (0, canon.index(rep), -w, rep)
            return (1, 0, -w, rep)

        cluster_weights.sort(key=order_key)
    else:
        cluster_weights.sort(key=lambda t: (-t[0], t[1]))

    order = [rep for _w, rep, _cl in cluster_weights]
    for n in norm_counts:
        if n not in norm_to_repr:
            norm_to_repr[n] = order[0] if order else n

    mapping = {raw: norm_to_repr[raw_to_norm[raw]] for raw in raw_counts}
    return mapping, order


@dataclass
class PhaseInfo:
    code: str  # P001
    name: str
    task_phase: int  # 0-based
    task_id: str  # phase-P001


@dataclass
class PhaseRegistry:
    """Canonical phases after fuzzy alignment; resolves raw G labels."""

    _by_name: dict[str, PhaseInfo] = field(default_factory=dict)
    _order: list[str] = field(default_factory=list)
    _raw_to_canonical: dict[str, str] = field(default_factory=dict)

    @classmethod
    def from_alignment(
        cls,
        raw_counts: dict[str, int],
        *,
        target_count: int = DEFAULT_PHASE_COUNT,
        canonical: list[str] | None = None,
    ) -> "PhaseRegistry":
        mapping, order = align_phase_names(
            raw_counts, target_count=target_count, canonical=canonical
        )
        reg = cls()
        reg._raw_to_canonical = dict(mapping)
        for idx, name in enumerate(order):
            code = f"P{idx + 1:03d}"
            reg._by_name[name] = PhaseInfo(
                code=code,
                name=name,
                task_phase=idx,
                task_id=f"phase-{code}",
            )
            reg._order.append(name)
        return reg

    def resolve_names(self, raw_text: str) -> list[str]:
        """Atomic raw labels in G → unique canonical phase names."""
        out: list[str] = []
        seen: set[str] = set()
        for raw in split_phase_names(raw_text):
            canon = self._raw_to_canonical.get(raw) or _normalize_phase_label(raw)
            if canon in self._by_name and canon not in seen:
                seen.add(canon)
                out.append(canon)
            elif canon not in seen and canon in self._by_name:
                seen.add(canon)
                out.append(canon)
        return out

    def resolve(self, raw_text: str) -> list[PhaseInfo]:
        return [self._by_name[n] for n in self.resolve_names(raw_text) if n in self._by_name]

    def get(self, name: str) -> PhaseInfo | None:
        return self._by_name.get(_norm(name))

    def all(self) -> list[PhaseInfo]:
        return [self._by_name[n] for n in self._order]

    def alignment_report(self, raw_counts: dict[str, int]) -> dict[str, Any]:
        by_canon: dict[str, list[dict[str, Any]]] = defaultdict(list)
        for raw, canon in self._raw_to_canonical.items():
            by_canon[canon].append({"raw": raw, "count": raw_counts.get(raw, 0)})
        return {
            "phaseCount": len(self._order),
            "phases": [
                {
                    "code": self._by_name[n].code,
                    "taskId": self._by_name[n].task_id,
                    "taskPhase": self._by_name[n].task_phase,
                    "name": n,
                    "aliases": sorted(by_canon.get(n, []), key=lambda x: -x["count"]),
                }
                for n in self._order
            ],
        }

    def __len__(self) -> int:
        return len(self._order)


def _default_base_params() -> dict[str, Any]:
    return {
        "cost": 0,
        "count": 1,
        "distSpec": {
            "hi": 1,
            "lambda": 0,
            "lo": 0,
            "mean": 1,
            "p": 1,
            "scale_lambda": 1,
            "scale_theta": 1,
            "shape_k": 1,
            "stddev": 0,
            "type": 5,
            "typeName": "DETERMINISTIC",
        },
        "distType": 5,
        "distTypeName": "DETERMINISTIC",
        "failureRate": 0,
        "mtbf": 0,
        "mttf": 0,
        "mttr": 0,
        "reliability": 1,
        "voteCount": 1,
        "weight": 0,
        "workingTimeFactor": 1,
    }


def _parse_subject_from_a3(value: Any) -> str:
    text = _norm(value)
    if not text:
        return ""
    for sep in ("：", ":"):
        if sep in text:
            right = text.split(sep, 1)[1].strip()
            if right and right not in {"/", "-", "—"}:
                return right
            return ""
    return ""


def _detect_header_bottom(worksheet) -> int:
    group_tops: list[int] = []
    for mr in worksheet.merged_cells.ranges:
        min_col, min_row, max_col, max_r = range_boundaries(str(mr))
        if min_row > 10 or max_r > 10:
            continue
        width = max_col - min_col + 1
        height = max_r - min_row + 1
        if height != 1:
            continue
        if min_col == 4 and width == 2:
            group_tops.append(min_row)
        elif min_col == 8 and width == 4:
            group_tops.append(min_row)
    if group_tops:
        return min(group_tops) + 1
    for mr in worksheet.merged_cells.ranges:
        min_col, min_row, max_col, max_r = range_boundaries(str(mr))
        if min_col == 1 and max_col == 1 and 4 <= min_row <= 6 and max_r == min_row + 1:
            return max_r
    return 6


# 与 C++ defaultFmeaExportColumnNames / COL 对齐的缺省中文列名（表头空时回退）
_DEFAULT_EXPORT_COLUMN_NAMES: dict[str, str] = {
    "module_code": "编码",
    "name": "产品",
    "function": "功能",
    "failure_mode_code": "故障模式编码",
    "failure_mode": "故障模式",
    "failure_cause": "故障原因",
    "phase_task": "任务阶段",
    "local_effect": "局部影响",
    "higher_effect": "高一层次影响",
    "final_effect": "最终影响",
    "severity": "严酷度",
    "occurrence": "发生度",
    "rpn": "风险指数",
    "detection_method": "故障检测方法",
    "design_measure": "设计改进措施",
    "compensation": "使用补偿措施",
    "remark": "备注",
}


def _cell_text(worksheet, row: int, col: int) -> str:
    raw = worksheet.cell(row=row, column=col).value
    if raw is None:
        return ""
    return str(raw).strip()


def _header_label(worksheet, header_row: int, col: int) -> str:
    """取叶表头；空则尝试上一行（合并组标题下的空叶格）。"""
    text = _cell_text(worksheet, header_row, col)
    if text:
        return text
    if header_row > 1:
        text = _cell_text(worksheet, header_row - 1, col)
        if text:
            return text
    return ""


def _csv_escape(field: str) -> str:
    if any(ch in field for ch in (",", '"', "\n", "\r")):
        return '"' + field.replace('"', '""') + '"'
    return field


def write_export_template_csv_from_workbook(workbook, out_path: Path) -> Path:
    """
    按导入 Excel 表头生成与「设置模板」相同格式的 CSV（含 exportMapping 段），
    供 AppSettings::FMECATemplatePath / loadExportMappingFromTemplateFile 使用。
    """
    sheet_names = list(workbook.sheetnames)
    if not sheet_names:
        raise ValueError("Workbook has no worksheets")
    # 与导入一致：Sheet0 常为系统总表，优先用有数据的装配表（若有）读表头
    ws = workbook[sheet_names[1]] if len(sheet_names) > 1 else workbook[sheet_names[0]]
    header_row = _detect_header_bottom(ws)
    lines = [
        "template:excel_import_auto",
        "description:从 Excel 导入自动生成的 FMEA 导出列映射",
        "exportMapping",
    ]
    for key, col in sorted(COL.items(), key=lambda kv: kv[1]):
        name = _header_label(ws, header_row, col)
        if not name:
            name = _DEFAULT_EXPORT_COLUMN_NAMES.get(key, key)
        lines.append(f"{key},{_csv_escape(name)},")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n".join(lines) + "\n", encoding="utf-8-sig")
    return out_path


def _is_module_code(code: str) -> bool:
    if not code:
        return False
    if code.isdigit():
        return True
    return bool(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._\-/]*", code))


def _parse_rpn(value: Any) -> int:
    if value is None or _norm(value) == "":
        return 0
    try:
        return int(float(value))
    except (TypeError, ValueError):
        return 0


def _severity_score(value: Any) -> int:
    s = _norm(value).upper()
    if not s:
        return 0
    if s.isdigit():
        return int(s)
    return _ROMAN.get(s, 0)


# Template has no dedicated D column; when RPN cannot recover D, use SOD mid-scale default
# (matches AppSettings FmeaImportDefaults.defaultDetection / FailureEvent SOD ctor).
_DEFAULT_DETECTION = 5


def _derive_detection(severity: int, occurrence: int, rpn: int) -> int:
    """If RPN≈S×O×D, recover D in 1..10; else fall back to _DEFAULT_DETECTION."""
    if severity <= 0 or occurrence <= 0 or rpn <= 0:
        return _DEFAULT_DETECTION
    denom = severity * occurrence
    if denom <= 0 or rpn % denom != 0:
        return _DEFAULT_DETECTION
    d = rpn // denom
    return d if 1 <= d <= 10 else _DEFAULT_DETECTION


def _prob_level_letter(value: Any) -> str:
    """军工危险可能性/发生度等级：返回 A–E，否则空串。纯字母等级不进 SOD occurrence。"""
    s = _norm(value).upper()
    if not s:
        return ""
    # 允许「C」「C级」「等级C」等：取首个 A–E 字母
    for ch in s:
        if "A" <= ch <= "E":
            # 若同时含 6–10 数字倾向 SOD 发生度，不按字母轨
            digits = "".join(c for c in s if c.isdigit())
            if digits and int(digits) >= 6:
                return ""
            return ch
    return ""


def _occurrence_score(value: Any) -> int:
    """SOD 发生度 1–10。A–E 字母留给 probLevel，不再折成 O。"""
    s = _norm(value).upper()
    if not s:
        return 0
    if s.isdigit():
        n = int(s)
        return n if 1 <= n <= 10 else 0
    # 纯 A–E：军工轨字段，不映射为 O
    if _prob_level_letter(s):
        return 0
    return _OCC_LETTER.get(s[0], 0) if s else 0


def _military_risk_index(prob_level: str, severity: int) -> int:
    if not prob_level or severity < 1 or severity > 4:
        return 0
    row = ord(prob_level[0].upper()) - ord("A")
    if row < 0 or row > 4:
        return 0
    return _MIL_RISK_INDEX[row][severity - 1]


def _build_sod_payload(severity: int, occurrence_raw: Any, detection: int) -> dict[str, Any]:
    """同时支持军工 probLevel 与 SOD occurrence；字母进 probLevel，数字进 occurrence。"""
    pl = _prob_level_letter(occurrence_raw)
    occ = _occurrence_score(occurrence_raw)
    sod: dict[str, Any] = {
        "severity": severity,
        "occurrence": occ,
        "detection": detection,
        "ap": "",
    }
    if pl:
        sod["probLevel"] = pl
        ri = _military_risk_index(pl, severity)
        if ri > 0:
            sod["riskIndex"] = ri
    return sod


def _numeric_parent_code(code: str, known: set[str]) -> str | None:
    if not code.isdigit():
        return None
    s = code
    candidates: list[str] = []
    for i in range(len(s) - 1, 0, -1):
        if s[i] == "0":
            continue
        parent = s[:i] + ("0" * (len(s) - i))
        if parent != code and parent in known:
            candidates.append(parent)
    if candidates:
        return candidates[0]
    for step in (1000, 100, 10):
        n = int(code)
        parent = str((n // step) * step)
        if parent != code and parent in known:
            return parent
    return None


def _natural_level_parent_code(child_code: str) -> str | None:
    """同一位宽下上推一级：11110→11100，11100→11000，11000→10000。"""
    if not child_code.isdigit() or not child_code:
        return None
    chars = list(child_code)
    for i in range(len(chars) - 1, -1, -1):
        if chars[i] != "0":
            chars[i] = "0"
            return "".join(chars)
    return None


def _hierarchy_child_step(parent_code: str) -> int:
    """11000→100（子级 11100/11200）；10000→1000（11000/12000）。"""
    if not parent_code.isdigit():
        return 1
    trailing = 0
    for c in reversed(parent_code):
        if c == "0":
            trailing += 1
        else:
            break
    if trailing <= 0:
        return 1
    return 10 ** max(trailing - 1, 0)


def _allocate_numeric_child_code(parent_code: str, used: set[str]) -> str | None:
    if not parent_code.isdigit():
        return None
    step = _hierarchy_child_step(parent_code)
    width = len(parent_code)
    base = int(parent_code)
    for k in range(1, 1000):
        cand = str(base + k * step).zfill(width)
        if cand not in used and cand != parent_code:
            return cand
    return None


def _reassign_synthetic_sheet_codes(nodes: dict[str, StructNode]) -> dict[str, StructNode]:
    """
    工作表主题若无列 A 编码，会生成 N+uuid 伪码（如 N18d80d45），树上看像随机 id。
    在父子关系已确定后，改为父级下的 NaturalNumeric 编码：
      - 优先由数字子码上推（子 11110/11120 → 父 11100）
      - 否则在父码下按步长分配（11000 下 → 11100、11200…）
    uuid / 名称不变，仅替换 showId(=code) 与 dict 键、parent_code 引用。
    伪父节点先于伪子节点改名，便于子级落到已数字化的父码下。
    """
    children_of: dict[str, list[str]] = defaultdict(list)
    for code, node in nodes.items():
        if node.parent_code:
            children_of[node.parent_code].append(code)

    renames: dict[str, str] = {}
    used = set(nodes.keys())
    remaining = {c for c in nodes if c.startswith("N")}

    def effective_parent(code: str) -> str | None:
        p = nodes[code].parent_code
        if not p:
            return None
        return renames.get(p, p)

    while remaining:
        # 父已非伪码（或不在 remaining）的节点可改名
        ready: list[str] = []
        for c in remaining:
            ep = effective_parent(c)
            if ep is None or not str(ep).startswith("N") or ep not in remaining:
                ready.append(c)
        ready.sort(key=lambda c: (effective_parent(c) or "", nodes[c].name, c))
        if not ready:
            break
        for code in ready:
            remaining.discard(code)
            parent = effective_parent(code) or ""
            inferred: str | None = None
            digit_kids = [k for k in children_of.get(code, []) if k.isdigit()]
            # 已改名的伪子也按新数字码参与上推
            for k in children_of.get(code, []):
                nk = renames.get(k, k)
                if nk.isdigit() and nk not in digit_kids:
                    digit_kids.append(nk)
            if digit_kids:
                votes: Counter[str] = Counter()
                for ch in digit_kids:
                    p = _natural_level_parent_code(ch)
                    if p and p != ch:
                        votes[p] += 1
                if votes:
                    inferred = votes.most_common(1)[0][0]

            if inferred and (inferred in used or inferred in renames.values()):
                inferred = None

            if not inferred and parent and parent.isdigit():
                inferred = _allocate_numeric_child_code(
                    parent, used | set(renames.values())
                )

            if not inferred:
                continue

            renames[code] = inferred
            used.add(inferred)

    if not renames:
        return nodes

    new_nodes: dict[str, StructNode] = {}
    for code, node in nodes.items():
        new_code = renames.get(code, code)
        new_parent = node.parent_code
        if new_parent and new_parent in renames:
            new_parent = renames[new_parent]
        new_nodes[new_code] = StructNode(
            code=new_code,
            name=node.name,
            uuid=node.uuid,
            parent_code=new_parent,
            description=node.description,
            module_type=node.module_type,
            is_sheet_subject=node.is_sheet_subject,
            phase_names=set(node.phase_names),
        )
    return new_nodes


@dataclass
class StructNode:
    code: str
    name: str
    uuid: str
    parent_code: str | None = None
    description: str = ""
    module_type: str = "Module"
    is_sheet_subject: bool = False
    phase_names: set[str] = field(default_factory=set)


@dataclass
class CauseRow:
    cause: str
    local_effect: str = ""
    higher_effect: str = ""
    final_effect: str = ""
    severity: Any = None
    occurrence: Any = None
    rpn: Any = None
    detection_method: str = ""
    design_measure: str = ""
    compensation: str = ""
    remark: str = ""
    phase_task: str = ""
    phase_names: list[str] = field(default_factory=list)
    function: str = ""


@dataclass
class FmGroup:
    owner_code: str
    owner_name: str
    mode_code: str
    mode_text: str
    causes: list[CauseRow] = field(default_factory=list)

    def all_phase_names(self) -> list[str]:
        seen: set[str] = set()
        out: list[str] = []
        for c in self.causes:
            for n in c.phase_names or split_phase_names(c.phase_task):
                if n not in seen:
                    seen.add(n)
                    out.append(n)
        return out


def _load_wb(path: Path):
    try:
        return load_workbook(path, data_only=False, rich_text=False)
    except TypeError:
        return load_workbook(path, data_only=False)


def _iter_data_rows(worksheet, data_start: int):
    last: dict[int, Any] = {}
    max_row = worksheet.max_row or data_start
    max_col = max(COL.values())
    for r in range(data_start, max_row + 1):
        explicit: dict[int, Any] = {}
        for c in range(1, max_col + 1):
            v = worksheet.cell(r, c).value
            if v is not None and _norm(v) != "":
                explicit[c] = v
                last[c] = v
        if not explicit:
            continue
        filled = {c: last[c] for c in last}
        yield r, explicit, filled


def _require_data_rows(workbook, sheet_names: list[str]) -> None:
    """
    表头齐全但数据区为空（或只填了空行）时，后续阶段归并/层级上推会抛
    「max() iterable argument is empty」这类内部错误。此处提前给出可读提示并终止导入。
    """
    usable: list[str] = []
    total_rows = 0
    for title in sheet_names:
        ws = workbook[title]
        data_start = _detect_header_bottom(ws) + 1
        rows = 0
        for _r, explicit, filled in _iter_data_rows(ws, data_start):
            code = _code_key(filled.get(COL["module_code"]))
            name = _norm(filled.get(COL["name"]))
            if not code or not name or not _is_module_code(code):
                continue
            if name in {"辕閯", "名称", "name"}:
                continue
            rows += 1
        if rows:
            usable.append(title)
            total_rows += rows
    if total_rows == 0:
        raise ValueError(
            "Excel 中没有可导入的数据行。\n"
            "请确认：① 第 5~6 行为两级表头（A 编码、B 产品、C 功能、F 故障原因、G 任务阶段）；"
            "② 第 7 行起每行至少有「编码」和「产品」；③ 工作表不是空模板。"
        )
    if not usable:
        raise ValueError("Excel 中的工作表均未解析到「编码 + 产品」，无法生成组成结构。")


def build_snapshots(
    workbook,
    *,
    phase_count: int = DEFAULT_PHASE_COUNT,
    canonical_phases: list[str] | None = None,
) -> tuple[dict[str, Any], dict[str, Any], dict[str, Any], dict[str, Any], dict[str, Any], dict[str, Any]]:
    """
    Returns:
      structure, mission_profile, phases_meta, phase_rbds{filename: doc}, fmea, stats
    """
    sheet_names = list(workbook.sheetnames)
    if not sheet_names:
        raise ValueError("工作簿中没有工作表，请检查所选 Excel 文件。")

    _require_data_rows(workbook, sheet_names)

    # Pass 1: collect G-column atomic labels for fuzzy alignment to N phases
    raw_phase_counts: dict[str, int] = defaultdict(int)
    for raw_title in sheet_names:
        ws = workbook[raw_title]
        data_start = _detect_header_bottom(ws) + 1
        last: dict[int, Any] = {}
        for r in range(data_start, (ws.max_row or data_start) + 1):
            v = ws.cell(r, COL["phase_task"]).value
            if v is not None and _norm(v) != "":
                last[COL["phase_task"]] = v
            g = last.get(COL["phase_task"])
            if g is None:
                continue
            for atom in split_phase_names(_norm(g)):
                raw_phase_counts[atom] += 1

    phases = PhaseRegistry.from_alignment(
        dict(raw_phase_counts),
        target_count=phase_count,
        canonical=canonical_phases,
    )
    alignment = phases.alignment_report(dict(raw_phase_counts))

    root_name = _norm(sheet_names[0])
    root_code = "00000"
    nodes: dict[str, StructNode] = {
        root_code: StructNode(
            code=root_code,
            name=root_name,
            uuid=module_uuid(root_code),
            parent_code=None,
            module_type="System",
            is_sheet_subject=True,
        )
    }
    name_to_codes: dict[str, set[str]] = defaultdict(set)
    name_to_codes[root_name].add(root_code)

    sheet_meta: list[dict[str, Any]] = []
    fm_groups: list[FmGroup] = []
    phase_modules: dict[str, list[str]] = defaultdict(list)
    phase_module_seen: dict[str, set[str]] = defaultdict(set)

    for raw_title in sheet_names:
        ws = workbook[raw_title]
        title = _norm(raw_title)
        header_bottom = _detect_header_bottom(ws)
        data_start = header_bottom + 1
        subject = _parse_subject_from_a3(ws.cell(3, 1).value)
        if not subject:
            subject = title
        if raw_title == sheet_names[0]:
            subject = root_name

        sheet_meta.append(
            {
                "raw_title": raw_title,
                "title": title,
                "subject": subject,
                "data_start": data_start,
            }
        )

        current_fm: FmGroup | None = None
        modules_on_sheet: list[tuple[str, str]] = []

        for _r, explicit, filled in _iter_data_rows(ws, data_start):
            code = _code_key(filled.get(COL["module_code"]))
            name = _norm(filled.get(COL["name"]))
            if not code or not name or not _is_module_code(code):
                continue
            if name in {"辕閯", "名称", "name"}:
                continue

            if code not in nodes:
                nodes[code] = StructNode(
                    code=code,
                    name=name,
                    uuid=module_uuid(code),
                    parent_code=None,
                    description=_norm(filled.get(COL["function"])),
                )
            else:
                fn = _norm(filled.get(COL["function"]))
                if fn and not nodes[code].description:
                    nodes[code].description = fn
            name_to_codes[name].add(code)
            if not modules_on_sheet or modules_on_sheet[-1][0] != code:
                modules_on_sheet.append((code, name))

            phase_raw = _norm(filled.get(COL["phase_task"]))
            phase_names = phases.resolve_names(phase_raw)
            for pn in phase_names:
                nodes[code].phase_names.add(pn)
                if code not in phase_module_seen[pn]:
                    phase_module_seen[pn].add(code)
                    phase_modules[pn].append(code)

            mode_code = _code_key(filled.get(COL["failure_mode_code"]))
            mode_text = _norm(filled.get(COL["failure_mode"]))
            cause = _norm(filled.get(COL["failure_cause"]))

            new_mode = COL["failure_mode_code"] in explicit or COL["failure_mode"] in explicit
            if mode_text or mode_code:
                if (
                    current_fm is None
                    or new_mode
                    or current_fm.owner_code != code
                    or (mode_code and current_fm.mode_code != mode_code)
                    or (mode_text and current_fm.mode_text != mode_text and new_mode)
                ):
                    current_fm = FmGroup(
                        owner_code=code,
                        owner_name=name,
                        mode_code=mode_code or "",
                        mode_text=mode_text or "",
                    )
                    fm_groups.append(current_fm)
                elif current_fm.owner_code == code:
                    if mode_text and not current_fm.mode_text:
                        current_fm.mode_text = mode_text
                    if mode_code and not current_fm.mode_code:
                        current_fm.mode_code = mode_code

            if current_fm is None or current_fm.owner_code != code:
                continue

            # New cause only when F (故障原因) is explicitly written on this row.
            # Continuation rows (e.g. only 设计改进措施) update the last cause.
            new_cause = COL["failure_cause"] in explicit and bool(cause)
            if new_cause or not current_fm.causes:
                if not cause and not new_cause:
                    # FM row without cause yet — still allow effect-only placeholder later
                    if not any(
                        k in explicit
                        for k in (
                            COL["local_effect"],
                            COL["higher_effect"],
                            COL["final_effect"],
                            COL["failure_mode"],
                            COL["failure_mode_code"],
                        )
                    ):
                        continue
                current_fm.causes.append(
                    CauseRow(
                        cause=cause,
                        local_effect=_norm(filled.get(COL["local_effect"])),
                        higher_effect=_norm(filled.get(COL["higher_effect"])),
                        final_effect=_norm(filled.get(COL["final_effect"])),
                        severity=filled.get(COL["severity"]),
                        occurrence=filled.get(COL["occurrence"]),
                        rpn=filled.get(COL["rpn"]),
                        detection_method=_norm(filled.get(COL["detection_method"])),
                        design_measure=_norm(filled.get(COL["design_measure"])),
                        compensation=_norm(filled.get(COL["compensation"])),
                        remark=_norm(filled.get(COL["remark"])),
                        phase_task=phase_raw,
                        phase_names=phase_names,
                        function=_norm(filled.get(COL["function"])),
                    )
                )
            else:
                last = current_fm.causes[-1]
                # Append extra design/compensation lines onto the same cause
                dm = _norm(filled.get(COL["design_measure"]))
                if COL["design_measure"] in explicit and dm:
                    last.design_measure = (
                        f"{last.design_measure}\n{dm}" if last.design_measure else dm
                    )
                cp = _norm(filled.get(COL["compensation"]))
                if COL["compensation"] in explicit and cp:
                    last.compensation = (
                        f"{last.compensation}\n{cp}" if last.compensation else cp
                    )
                rm = _norm(filled.get(COL["remark"]))
                if COL["remark"] in explicit and rm:
                    last.remark = f"{last.remark}\n{rm}" if last.remark else rm
                if COL["phase_task"] in explicit and phase_names:
                    for pn in phase_names:
                        if pn not in last.phase_names:
                            last.phase_names.append(pn)
                    if phase_raw:
                        last.phase_task = phase_raw
                # Fill analysis scores if this continuation carries them
                if last.severity is None and filled.get(COL["severity"]) is not None:
                    last.severity = filled.get(COL["severity"])
                if last.occurrence is None and filled.get(COL["occurrence"]) is not None:
                    last.occurrence = filled.get(COL["occurrence"])
                if last.rpn is None and filled.get(COL["rpn"]) is not None:
                    last.rpn = filled.get(COL["rpn"])
                if not last.local_effect:
                    last.local_effect = _norm(filled.get(COL["local_effect"]))
                if not last.higher_effect:
                    last.higher_effect = _norm(filled.get(COL["higher_effect"]))
                if not last.final_effect:
                    last.final_effect = _norm(filled.get(COL["final_effect"]))
                if not last.detection_method:
                    last.detection_method = _norm(filled.get(COL["detection_method"]))

        sheet_meta[-1]["modules"] = modules_on_sheet

    # --- sheet subject nodes ---
    sheet_subject_codes: dict[str, str] = {root_name: root_code}
    for meta in sheet_meta:
        subject = meta["subject"]
        if subject in sheet_subject_codes:
            continue
        codes = name_to_codes.get(subject) or set()
        if len(codes) >= 1:
            code = sorted(codes)[0]
            sheet_subject_codes[subject] = code
            nodes[code].is_sheet_subject = True
            continue
        syn = "N" + uuid.uuid5(_UUID_NS, f"sheet:{subject}").hex[:8]
        nodes[syn] = StructNode(
            code=syn,
            name=subject,
            uuid=name_uuid(subject),
            parent_code=None,
            module_type="Module",
            is_sheet_subject=True,
        )
        name_to_codes[subject].add(syn)
        sheet_subject_codes[subject] = syn

    for meta in sheet_meta:
        subject = meta["subject"]
        parent_code = sheet_subject_codes.get(subject)
        if not parent_code:
            continue
        for code, _name in meta.get("modules") or []:
            if code == parent_code:
                continue
            node = nodes[code]
            if node.parent_code is None:
                node.parent_code = parent_code
            elif node.parent_code == root_code and parent_code != root_code:
                node.parent_code = parent_code

    titles = [m["title"] for m in sheet_meta]

    def longest_title_prefix_parent(title: str) -> str | None:
        best = None
        for other in titles:
            if other != title and title.startswith(other):
                if best is None or len(other) > len(best):
                    best = other
        return best

    known_codes = set(nodes)

    for meta in sheet_meta:
        subject = meta["subject"]
        scode = sheet_subject_codes[subject]
        node = nodes[scode]
        if scode == root_code or node.parent_code is not None:
            continue
        pref = longest_title_prefix_parent(meta["title"])
        if pref:
            for m in sheet_meta:
                if m["title"] == pref:
                    node.parent_code = sheet_subject_codes.get(m["subject"])
                    break
            if node.parent_code:
                continue
        child_codes = [c for c, _ in meta.get("modules") or [] if c.isdigit()]
        if child_codes:
            child_codes.sort(key=lambda x: (len(x), x))
            for ch in child_codes:
                p = _numeric_parent_code(ch, known_codes - {scode})
                if p and p != scode:
                    node.parent_code = p
                    break
        if node.parent_code is None:
            node.parent_code = root_code

    for code, node in nodes.items():
        if code == root_code or node.parent_code is not None:
            continue
        p = _numeric_parent_code(code, set(nodes) - {code}) if code.isdigit() else None
        node.parent_code = p or root_code

    # 将 N+uuid 伪 showId 改为父级下层级编码（11000→11100/11200），避免树/RBD 显示成随机码
    nodes = _reassign_synthetic_sheet_codes(nodes)
    for subject, scode in list(sheet_subject_codes.items()):
        if scode in nodes:
            continue
        for n in nodes.values():
            if n.is_sheet_subject and n.name == subject:
                sheet_subject_codes[subject] = n.code
                break

    for code, node in nodes.items():
        node.module_type = "System" if code == root_code else "Module"

    # Propagate phases up to ancestors (a parent participates if any child does)
    def ancestors(code: str) -> list[str]:
        out = []
        seen = set()
        cur = nodes[code].parent_code
        while cur and cur in nodes and cur not in seen:
            out.append(cur)
            seen.add(cur)
            cur = nodes[cur].parent_code
        return out

    for code, node in list(nodes.items()):
        for pn in list(node.phase_names):
            for anc in ancestors(code):
                nodes[anc].phase_names.add(pn)
                if anc not in phase_module_seen[pn]:
                    # ancestors participate but series RBD prefers direct participants;
                    # still record on node attributes
                    pass

    tree = _structure_json(nodes, phases)
    mission_root = mission_uuid(root_name)
    mission_profile, phases_meta, phase_rbds = _mission_snapshots(
        root_name=root_name,
        root_uuid=nodes[root_code].uuid,
        mission_root_uuid=mission_root,
        phases=phases,
        phase_modules=phase_modules,
        nodes=nodes,
    )
    fmea = _fmea_json(fm_groups, nodes, phases)
    stats = {
        "sheets": len(sheet_names),
        "nodes": len(nodes),
        "fm_groups": len(fm_groups),
        "causes": sum(len(g.causes) for g in fm_groups),
        "phases": len(phases),
        "phase_rbd_files": len(phase_rbds),
        "fmea_events": len(fmea.get("failureEventRoots") or []),
        "phase_alignment": alignment,
    }
    return tree, mission_profile, phases_meta, phase_rbds, fmea, stats


def _structure_json(nodes: dict[str, StructNode], phases: PhaseRegistry) -> dict[str, Any]:
    out_nodes = []
    for code in sorted(nodes.keys(), key=lambda c: (c.startswith("N"), c)):
        n = nodes[code]
        parent_uuid = ""
        if n.parent_code and n.parent_code in nodes:
            parent_uuid = nodes[n.parent_code].uuid
        phase_infos = [phases.get(pn) for pn in sorted(n.phase_names) if phases.get(pn)]
        phase_infos = [p for p in phase_infos if p is not None]
        # keep registry order
        phase_infos_ordered = [p for p in phases.all() if p.name in n.phase_names]
        out_nodes.append(
            {
                "uuid": n.uuid,
                "showId": n.code,
                "name": n.name,
                "description": n.description,
                "moduleType": n.module_type,
                "parentUuid": parent_uuid,
                "childrenUuids": "",
                "baseParams": _default_base_params(),
                "attributes": {
                    "taskPhaseCodes": [p.code for p in phase_infos_ordered],
                    "taskPhaseIds": [p.task_id for p in phase_infos_ordered],
                    "taskPhaseNames": [p.name for p in phase_infos_ordered],
                    "taskPhaseIndices": [p.task_phase for p in phase_infos_ordered],
                },
            }
        )
    return {
        "hierarchy": {"rule": "NumericLike", "delimiters": ["."]},
        "nodes": out_nodes,
    }


def _sort_module_codes(codes: list[str]) -> list[str]:
    def key(c: str):
        if c.isdigit():
            return (0, int(c), c)
        return (1, 0, c)

    return sorted(codes, key=key)


def _series_rbd_document(
    phase: PhaseInfo,
    root_uuid: str,
    module_codes: list[str],
    nodes: dict[str, StructNode],
) -> dict[str, Any]:
    """Build a GraphDocument: participating modules in full series chain."""
    ordered = _sort_module_codes([c for c in module_codes if c in nodes])
    graph_uuid = f"{phase.task_id}_{root_uuid}"
    g_nodes: list[dict[str, Any]] = []
    connections: list[dict[str, Any]] = []
    x = 0
    node_ids: list[int] = []
    for i, code in enumerate(ordered):
        n = nodes[code]
        node_id = i + 2  # match sample style starting at 2
        node_ids.append(node_id)
        scoped_uuid = f"{phase.task_id}_{n.uuid}"
        g_nodes.append(
            {
                "nodeId": str(node_id),
                "uuid": scoped_uuid,
                "caption": n.name,
                "showId": n.code,
                "nodeRole": 0,
                "structureGroupId": "",
                "position": {"x": x, "y": 0},
                "inputPorts": [
                    {
                        "index": 1,
                        "name": "Input1",
                        "displayName": "输入",
                        "paraType": "INPUT",
                        "dataType": "double",
                        "unit": "10^(-9)/h",
                        "description": "",
                        "repeated": 1,
                    }
                ],
                "outputPorts": [
                    {
                        "index": 1,
                        "name": "Output1",
                        "displayName": "输出",
                        "paraType": "OUTPUT",
                        "dataType": "double",
                        "unit": "10^(-9)/h",
                        "description": "",
                        "repeated": 1,
                    }
                ],
                "internal": {
                    "implementClassName": "CSeriesModel",
                    "modelLibName": "ReliabilityModelLib",
                    "name": "CSeriesModel",
                    "content": "0.999;0;1;1",
                    "description": "",
                },
            }
        )
        x += 160
        if i > 0:
            connections.append(
                {
                    "connectionType": 0,
                    "outNodeId": node_ids[i - 1],
                    "outPortIndex": 0,
                    "inNodeId": node_id,
                    "inPortIndex": 0,
                    "weight": 1,
                }
            )
    return {
        "uuid": graph_uuid,
        "structureGroups": [],
        "nodes": g_nodes,
        "connections": connections,
    }


def _mission_snapshots(
    *,
    root_name: str,
    root_uuid: str,
    mission_root_uuid: str,
    phases: PhaseRegistry,
    phase_modules: dict[str, list[str]],
    nodes: dict[str, StructNode],
) -> tuple[dict[str, Any], dict[str, Any], dict[str, Any]]:
    phase_list = phases.all()
    phase_uuids = [phase_node_uuid(p.task_id) for p in phase_list]

    mission_nodes: list[dict[str, Any]] = [
        {
            "uuid": mission_root_uuid,
            "show_id": "0",
            "name": f"{root_name}-任务剖面",
            "type": "MissionProfileRoot",
            "innerType": "MissionProfileRoot",
            "parentUuid": "",
            "childrenUuids": phase_uuids,
            "taskInfo": {
                "enable": True,
                "taskPhase": -1,
                "taskId": mission_root_uuid,
                "taskName": f"{root_name}-任务剖面",
                "taskDescribe": "由 FMEA Excel G列任务阶段自动生成（阶段全串联）",
                "rbdModelId": "",
                "taskFlowChart": "",
                "subTaskFlowCharts": [],
                "taskTime": 0,
                "confiLevel": 0.9,
                "startTime": 0,
                "agingTemp": 0,
                "targetRate": 0,
                "strFailureRate": "",
                "strMTTRs": "",
                "reliability": 0,
            },
        }
    ]

    phases_meta_list: list[dict[str, Any]] = []
    phase_rbds: dict[str, Any] = {}
    start_time = 0.0
    default_duration = 1.0

    for p in phase_list:
        flow_rel = f"phaseRBD/{p.task_id}_{root_uuid}.json"
        mods = phase_modules.get(p.name) or []
        rbd = _series_rbd_document(p, root_uuid, mods, nodes)
        phase_rbds[f"{p.task_id}_{root_uuid}.json"] = rbd

        puuid = phase_node_uuid(p.task_id)
        task_info = {
            "enable": True,
            "taskPhase": p.task_phase,
            "taskId": p.task_id,
            "taskName": p.name,
            "taskDescribe": f"阶段编码 {p.code}",
            "rbdModelId": "",
            "taskFlowChart": flow_rel,
            "subTaskFlowCharts": [flow_rel],
            "taskTime": default_duration,
            "confiLevel": 0.9,
            "startTime": start_time,
            "agingTemp": 25.0,
            "targetRate": 0.99,
            "strFailureRate": "",
            "strMTTRs": "",
            "reliability": 0.0,
        }
        mission_nodes.append(
            {
                "uuid": puuid,
                "show_id": p.code,
                "name": p.name,
                "type": "PhaseTask",
                "innerType": "RBDPhaseTask",
                "parentUuid": mission_root_uuid,
                "childrenUuids": [],
                "taskInfo": task_info,
            }
        )
        phases_meta_list.append(dict(task_info))
        start_time += default_duration

    mission_profile = {"roots": [mission_root_uuid], "nodes": mission_nodes}
    phases_doc = {
        "version": 1,
        "generatedAt": datetime.now(timezone.utc).astimezone().isoformat(timespec="seconds"),
        "missionProfileRootUuid": mission_root_uuid,
        "missionName": f"{root_name}-任务剖面",
        "phases": phases_meta_list,
        "phaseOrder": "series",
        "phaseCodes": [{"code": p.code, "taskId": p.task_id, "taskName": p.name, "taskPhase": p.task_phase} for p in phase_list],
    }
    return mission_profile, phases_doc, phase_rbds


def _fmea_json(
    groups: list[FmGroup],
    nodes: dict[str, StructNode],
    phases: PhaseRegistry,
) -> dict[str, Any]:
    """Emit each failure mode once per participating task phase."""
    events: list[dict[str, Any]] = []

    for g in groups:
        if not g.mode_text and not g.mode_code:
            continue
        if g.owner_code not in nodes:
            continue
        owner_uuid = nodes[g.owner_code].uuid
        mode_desc = g.mode_text or f"FM-{g.mode_code}"

        phase_names = g.all_phase_names()
        phase_infos = [phases.get(n) for n in phase_names]
        phase_infos = [p for p in phase_infos if p is not None]
        if not phase_infos:
            phase_infos = [None]  # type: ignore[list-item]

        for phase in phase_infos:
            phase_code = phase.code if phase else ""
            phase_number = phase.task_phase if phase else -1
            task_id = phase.task_id if phase else ""
            fid = fm_id(g.owner_code, g.mode_code, mode_desc, phase_code)

            sev = occ = rpn = det = 0
            effects: list[dict[str, Any]] = []
            child_ids: list[str] = []

            # Causes that belong to this phase (or unscoped if phase is None)
            cause_rows: list[tuple[int, CauseRow]] = []
            for i, cause in enumerate(g.causes):
                c_phases = cause.phase_names or split_phase_names(cause.phase_task)
                if phase is None:
                    if c_phases:
                        continue
                    cause_rows.append((i, cause))
                else:
                    if not c_phases or phase.name in c_phases:
                        cause_rows.append((i, cause))

            # Analysis scores + single effect chain from first populated cause row
            effect_src: CauseRow | None = None
            root_prob = ""
            for i, cause in cause_rows:
                if cause.severity is not None and sev == 0:
                    sev = _severity_score(cause.severity)
                if cause.occurrence is not None and occ == 0:
                    occ = _occurrence_score(cause.occurrence)
                # 军工：根 FM 取原因中最严重可能性（A 最严重）
                pl = _prob_level_letter(cause.occurrence)
                if pl and (not root_prob or pl < root_prob):
                    root_prob = pl
                if cause.rpn is not None and rpn == 0:
                    rpn = _parse_rpn(cause.rpn)
                if effect_src is None and (
                    cause.local_effect or cause.higher_effect or cause.final_effect
                ):
                    effect_src = cause

            det = _derive_detection(sev, occ, rpn)

            if effect_src is not None:
                effects.append(
                    {
                        "id": f"eff-{fid}-0",
                        "owner": owner_uuid,
                        "description": effect_src.local_effect or mode_desc,
                        "targetNode": owner_uuid,
                        "localEffect": effect_src.local_effect,
                        "cascadingEffect": effect_src.higher_effect,
                        "finalEffect": effect_src.final_effect,
                        "severity": sev or _severity_score(effect_src.severity),
                        "severityRationale": "",
                    }
                )

            seen_causes: set[str] = set()
            for i, cause in cause_rows:
                if not cause.cause or cause.cause in seen_causes:
                    continue
                seen_causes.add(cause.cause)
                c_sev = _severity_score(cause.severity) or sev
                c_occ = _occurrence_score(cause.occurrence) or occ
                c_rpn = _parse_rpn(cause.rpn) or rpn
                c_det = _derive_detection(c_sev, c_occ, c_rpn) or det
                c_sod = _build_sod_payload(c_sev, cause.occurrence, c_det)
                if c_sod.get("occurrence", 0) == 0 and c_occ:
                    c_sod["occurrence"] = c_occ
                cid = fc_id(fid, cause.cause, i)
                child_ids.append(cid)
                events.append(
                    {
                        "id": cid,
                        "description": cause.cause,
                        "owner": owner_uuid,
                        "type": 0,
                        "phaseNumber": phase_number,
                        "lambda": 0,
                        "missionTime": 0,
                        "probability": 0,
                        "riskPriority": c_rpn,
                        "sod": c_sod,
                        "phaseLambda": {task_id: 0} if task_id else {},
                        "phaseOccurrence": {task_id: c_sod.get("occurrence", 0)} if task_id and c_sod.get("occurrence") else {},
                        "phaseDetection": {task_id: c_det} if task_id and c_det else {},
                        "improvementCompleted": False,
                        "effects": [],
                        "childIds": [],
                        "attributes": {
                            "phase_task": cause.phase_task,
                            "phase_code": phase_code,
                            "phase_id": task_id,
                            "rpn": c_rpn,
                            "severity_raw": _norm(cause.severity),
                            "occurrence_raw": _norm(cause.occurrence),
                            "detection_method": cause.detection_method,
                            "design_measure": cause.design_measure,
                            "compensation": cause.compensation,
                            "remark": cause.remark,
                        },
                    }
                )

            phase_lambda = {}
            phase_occ = {}
            phase_det = {}
            if task_id:
                phase_lambda[task_id] = 0
                if occ:
                    phase_occ[task_id] = occ
                if det:
                    phase_det[task_id] = det

            root_sod = _build_sod_payload(sev, root_prob or occ, det)
            if root_prob:
                root_sod["probLevel"] = root_prob
                ri = _military_risk_index(root_prob, sev)
                if ri > 0:
                    root_sod["riskIndex"] = ri
            if occ and not root_sod.get("occurrence"):
                root_sod["occurrence"] = occ
            events.append(
                {
                    "id": fid,
                    "description": mode_desc,
                    "owner": owner_uuid,
                    "type": 0,
                    "phaseNumber": phase_number,
                    "lambda": 0,
                    "missionTime": 0,
                    "probability": 0,
                    "riskPriority": rpn,
                    "sod": root_sod,
                    "phaseLambda": phase_lambda,
                    "phaseOccurrence": phase_occ,
                    "phaseDetection": phase_det,
                    "improvementCompleted": False,
                    "effects": effects,
                    "childIds": child_ids,
                    "attributes": {
                        "failure_mode_code": g.mode_code,
                        "module_code": g.owner_code,
                        "module_name": g.owner_name,
                        "phase_code": phase_code,
                        "phase_id": task_id,
                        "phase_name": phase.name if phase else "",
                        "phase_task": ";".join(phase_names),
                        "rpn": rpn,
                        "detection_method": (effect_src.detection_method if effect_src else "")
                        or (cause_rows[0][1].detection_method if cause_rows else ""),
                    },
                }
            )

    return {
        "meta": {
            "source": "excel_fmea_to_snapshots",
            "bundleRole": "master_multi_phase_template",
            "phaseBinding": "per_phase_instance",
        },
        "failureEventRoots": events,
    }


def convert_file(
    input_path: Path,
    out_dir: Path,
    *,
    phase_count: int = DEFAULT_PHASE_COUNT,
    canonical_phases: list[str] | None = None,
) -> dict[str, Any]:
    if not _HAS_OPENPYXL or load_workbook is None:
        raise RuntimeError("请在应用 Python 环境安装 openpyxl（pip install openpyxl）")
    wb = _load_wb(input_path)
    tree, mission, phases_doc, phase_rbds, fmea, stats = build_snapshots(
        wb,
        phase_count=phase_count,
        canonical_phases=canonical_phases,
    )
    out_dir.mkdir(parents=True, exist_ok=True)
    stem = input_path.stem

    tree_path = out_dir / f"{stem}_module_tree.json"
    mission_path = out_dir / f"{stem}_mission_profile.json"
    phases_path = out_dir / f"{stem}_phases.json"
    fmea_path = out_dir / f"{stem}_fmea.json"
    align_path = out_dir / f"{stem}_phase_alignment.json"
    rbd_dir = out_dir / "phaseRBD"
    rbd_dir.mkdir(parents=True, exist_ok=True)

    # clear old phaseRBD files to avoid stale P006+ leftovers
    for old in rbd_dir.glob("*.json"):
        old.unlink()

    tree_path.write_text(json.dumps(tree, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    mission_path.write_text(json.dumps(mission, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    phases_path.write_text(json.dumps(phases_doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    fmea_path.write_text(json.dumps(fmea, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    align_path.write_text(
        json.dumps(stats.get("phase_alignment") or {}, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    for fname, doc in phase_rbds.items():
        (rbd_dir / fname).write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

    export_template_path = out_dir / f"{stem}_fmea_export_template.csv"
    write_export_template_csv_from_workbook(wb, export_template_path)

    stats.update(
        {
            "tree_path": str(tree_path),
            "mission_path": str(mission_path),
            "phases_path": str(phases_path),
            "fmea_path": str(fmea_path),
            "phase_alignment_path": str(align_path),
            "phase_rbd_dir": str(rbd_dir),
            "export_template_path": str(export_template_path),
        }
    )
    return stats


def run_convert(payload: dict) -> dict:
    """Embedded PythonEngine::callJson entry (aligned with tensor_analysis_runner.run_analyzer)."""
    if not isinstance(payload, dict):
        return {"ok": False, "error": "payload must be a dict"}
    if not _HAS_OPENPYXL:
        return {
            "ok": False,
            "error": "请在应用 Python 环境安装 openpyxl（pip install openpyxl）",
        }

    raw_in = payload.get("input_path") or payload.get("inputPath")
    raw_out = payload.get("out_dir") or payload.get("outDir")
    if not raw_in:
        return {"ok": False, "error": "input_path / inputPath missing"}
    if not raw_out:
        return {"ok": False, "error": "out_dir / outDir missing"}

    try:
        phase_count = int(payload.get("phase_count") or payload.get("phaseCount") or DEFAULT_PHASE_COUNT)
    except (TypeError, ValueError):
        return {"ok": False, "error": "phase_count / phaseCount must be an int"}
    if phase_count <= 0:
        return {"ok": False, "error": "phase_count must be >= 1"}

    canon_raw = payload.get("canonical_phases")
    if canon_raw is None:
        canon_raw = payload.get("canonicalPhases")
    canonical: list[str] | None
    if canon_raw is None:
        canonical = None
    elif isinstance(canon_raw, str):
        canonical = [x.strip() for x in canon_raw.split(",") if x.strip()] or None
    elif isinstance(canon_raw, (list, tuple)):
        canonical = [str(x).strip() for x in canon_raw if str(x).strip()] or None
    else:
        return {"ok": False, "error": "canonical_phases must be list[str] or comma-separated string"}

    try:
        input_path = Path(str(raw_in)).expanduser().resolve()
        out_dir = Path(str(raw_out)).expanduser().resolve()
        if not input_path.exists():
            return {"ok": False, "error": f"input not found: {input_path}"}
        if input_path.suffix.lower() not in (".xlsx", ".xlsm"):
            return {"ok": False, "error": "only .xlsx/.xlsm supported"}
        stats = convert_file(
            input_path,
            out_dir,
            phase_count=phase_count,
            canonical_phases=canonical,
        )
    except Exception as exc:  # noqa: BLE001 — return to C++; do not raise into pybind
        return {"ok": False, "error": str(exc)}

    def _abs(key: str) -> str:
        return str(Path(stats[key]).resolve())

    out: dict[str, Any] = {
        "ok": True,
        "tree_path": _abs("tree_path"),
        "mission_path": _abs("mission_path"),
        "phases_path": _abs("phases_path"),
        "fmea_path": _abs("fmea_path"),
        "phase_rbd_dir": _abs("phase_rbd_dir"),
        "phase_alignment_path": _abs("phase_alignment_path"),
        "stats": stats,
    }
    if stats.get("export_template_path"):
        out["export_template_path"] = _abs("export_template_path")
    return out


def _parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(
        description=(
            "Convert FMEA Excel to module_tree + mission(phases series) + "
            "phaseRBD + failureEventRoots JSON"
        )
    )
    p.add_argument("input", help="Input .xlsx/.xlsm (e.g. samples/fmea-obfuscate.xlsx)")
    p.add_argument("-o", "--out-dir", default="", help="Output directory (default: input folder)")
    p.add_argument(
        "--phase-count",
        type=int,
        default=DEFAULT_PHASE_COUNT,
        help=f"Fuzzy-align G-column labels into this many phases (default: {DEFAULT_PHASE_COUNT})",
    )
    p.add_argument(
        "--canonical-phases",
        default=",".join(DEFAULT_CANONICAL_PHASES),
        help=(
            "Comma-separated canonical phase names used as alignment anchors "
            f"(default: {','.join(DEFAULT_CANONICAL_PHASES)}). "
            "Pass empty string to disable anchors and cluster by similarity only."
        ),
    )
    return p.parse_args()


def main() -> int:
    if not _HAS_OPENPYXL:
        print("请在应用 Python 环境安装 openpyxl（pip install openpyxl）", file=sys.stderr)
        return 1
    args = _parse_args()
    input_path = Path(args.input).expanduser().resolve()
    if not input_path.exists():
        print(f"Input not found: {input_path}", file=sys.stderr)
        return 2
    if input_path.suffix.lower() not in (".xlsx", ".xlsm"):
        print("Only .xlsx/.xlsm supported", file=sys.stderr)
        return 2
    if args.phase_count <= 0:
        print("--phase-count must be >= 1", file=sys.stderr)
        return 2
    out_dir = Path(args.out_dir).expanduser().resolve() if args.out_dir else input_path.parent
    canonical = [x.strip() for x in (args.canonical_phases or "").split(",") if x.strip()]
    try:
        stats = convert_file(
            input_path,
            out_dir,
            phase_count=args.phase_count,
            canonical_phases=canonical or None,
        )
    except Exception as exc:
        print(f"Failed: {exc}", file=sys.stderr)
        return 1
    print("Conversion completed")
    print(f"  sheets: {stats['sheets']}")
    print(f"  structure nodes: {stats['nodes']}")
    print(f"  task phases: {stats['phases']}")
    align = stats.get("phase_alignment") or {}
    for ph in align.get("phases") or []:
        alias_n = len(ph.get("aliases") or [])
        # Avoid console encoding issues on Windows GBK.
        safe_name = ph["name"].encode("ascii", "backslashreplace").decode("ascii")
        print(f"    {ph['code']} {safe_name} (aliases={alias_n})")
    print(f"  FM groups: {stats['fm_groups']} -> FMEA events: {stats['fmea_events']}")
    print(f"  module_tree: {stats['tree_path']}")
    print(f"  mission_profile: {stats['mission_path']}")
    print(f"  phases: {stats['phases_path']}")
    print(f"  phase_alignment: {stats['phase_alignment_path']}")
    print(f"  phaseRBD: {stats['phase_rbd_dir']} ({stats['phase_rbd_files']} files)")
    print(f"  fmea: {stats['fmea_path']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
