"""Layered quality evaluation algorithms for HD upscaling and asset mapping."""

from .standards import load_standards, infer_category
from .metrics_basic import compute_basic_metrics, compute_temporal_metrics
from .face_gate import detect_face_roi, compute_face_metrics
from .metrics_iqa import OptionalIqaEvaluator
from .vlm_judge import (
    ManagedLocalVlmServer,
    VlmConfig,
    VlmJudge,
    build_vlm_audit_sheet,
    resolve_default_vlm_config,
)
from .scoring import evaluate_item, aggregate_summary

__all__ = [
    "load_standards",
    "infer_category",
    "compute_basic_metrics",
    "compute_temporal_metrics",
    "detect_face_roi",
    "compute_face_metrics",
    "OptionalIqaEvaluator",
    "ManagedLocalVlmServer",
    "VlmConfig",
    "VlmJudge",
    "build_vlm_audit_sheet",
    "resolve_default_vlm_config",
    "evaluate_item",
    "aggregate_summary",
]
