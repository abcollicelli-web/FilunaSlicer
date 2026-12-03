#!/usr/bin/env python3
"""Source-level regression contracts for Snapmaker U1 parity toggles.

These guard option spelling, defaults, and native emission branches.
Actual M104/M109 and Klipper G-code behavior must also be checked in the
fresh Windows executable's native proof before parity approval.
"""
import json
import pathlib
import unittest

from filuna_u1_parity_gate import evaluate_parity_gate

ROOT = pathlib.Path(__file__).resolve().parents[1]

class SnapmakerParitySourceContracts(unittest.TestCase):
    def test_toolchange_wait_default_and_native_branch(self):
        h = (ROOT / "src/libslic3r/PrintConfig.hpp").read_text(encoding="utf-8")
        cpp = (ROOT / "src/libslic3r/PrintConfig.cpp").read_text(encoding="utf-8")
        g = (ROOT / "src/libslic3r/GCode.cpp").read_text(encoding="utf-8")
        self.assertIn("((ConfigOptionBool,               tool_change_temprature_wait))", h)
        section = cpp.split('this->add("tool_change_temprature_wait", coBool)',1)[1].split('this->add(',1)[0]
        self.assertIn("ConfigOptionBool(true)",section)
        self.assertIn("gcodegen.config().tool_change_temprature_wait.value",g)
        self.assertIn("set_temperature(this->_get_temp(gcodegen), gcodegen.config().tool_change_temprature_wait.value",g)
        profile = json.loads((ROOT / "resources/profiles/Snapmaker/machine/Snapmaker U1 (0.4 nozzle).json").read_text(encoding="utf-8"))
        proof = (ROOT / "lab/filuna_u1_native_fourtool_proof.py").read_text(encoding="utf-8")
        self.assertEqual(profile.get("tool_change_temprature_wait"), "0")
        self.assertIn('leaf_profile_cfg.get("tool_change_temprature_wait")', proof)
        self.assertIn('machine_cfg["tool_change_temprature_wait"] = str(leaf_wait)', proof)

    def test_packaged_u1_change_tool_macro_matches_oem_241_contract(self):
        profile = json.loads((ROOT / "resources/profiles/Snapmaker/machine/Snapmaker U1 (0.4 nozzle).json").read_text(encoding="utf-8"))
        macro = profile.get("change_filament_gcode", "")
        self.assertIn("date: 20261003", macro)
        self.assertIn('if print_sequence == \\"by object\\" then', macro)
        self.assertIn('move_z = max_print_height;', macro)
        self.assertIn('G90\\nG1 Z', macro)
        self.assertIn('G91\\nG1 Z', macro)
        self.assertIn(r'\"M104 S\"', macro)
        self.assertNotIn(r'\"M109 S\"', macro)
        proof = (ROOT / "lab/filuna_u1_native_fourtool_proof.py").read_text(encoding="utf-8")
        self.assertIn('machine_cfg["change_filament_gcode"] = leaf_macro', proof)
        self.assertIn('"packaged_leaf_macro_exercised": True', proof)

    def test_standby_policy_is_profile_opt_in_and_default_preserving(self):
        h = (ROOT / "src/libslic3r/PrintConfig.hpp").read_text(encoding="utf-8")
        cpp = (ROOT / "src/libslic3r/PrintConfig.cpp").read_text(encoding="utf-8")
        g = (ROOT / "src/libslic3r/GCode.cpp").read_text(encoding="utf-8")
        profile = (ROOT / "resources/profiles/Snapmaker/machine/Snapmaker U1 (0.4 nozzle).json").read_text(encoding="utf-8")
        vendor = (ROOT / "FILUNA/fabricantes/snapmaker/vendor.yaml").read_text(encoding="utf-8")
        proof = (ROOT / "lab/filuna_u1_native_fourtool_proof.py").read_text(encoding="utf-8")
        self.assertIn("preserve_standby_temperature_after_last_use", h)
        section = cpp.split('this->add("preserve_standby_temperature_after_last_use", coBool)',1)[1].split('this->add(',1)[0]
        self.assertIn("ConfigOptionBool(false)", section)
        self.assertIn("gcodegen.config().preserve_standby_temperature_after_last_use.value", g)
        self.assertIn("if (!preserve_standby_temperature_after_last_use && gcodegen.m_print != nullptr", g)
        self.assertNotIn("Snapmaker U1", g)
        self.assertIn('"preserve_standby_temperature_after_last_use": "1"', profile)
        self.assertIn('"preserve_standby_temperature_after_last_use": true', vendor)
        self.assertIn('machine_cfg["preserve_standby_temperature_after_last_use"] = "1"', proof)

    def test_inter_layer_forecast_override_is_u1_scoped_and_default_preserving(self):
        header = (ROOT / "src/libslic3r/GCode/ToolOrderUtils.hpp").read_text(encoding="utf-8")
        cpp = (ROOT / "src/libslic3r/GCode/ToolOrderUtils.cpp").read_text(encoding="utf-8")
        ordering = (ROOT / "src/libslic3r/GCode/ToolOrdering.cpp").read_text(encoding="utf-8")
        self.assertIn("bool enable_inter_layer_forecast = true", header)
        self.assertIn("bool use_forcast = enable_inter_layer_forecast &&", cpp)
        self.assertIn('print_config->printer_model.value == "Snapmaker U1"', ordering)
        self.assertIn("FILUNA_QA_SNAPMAKER_U1_TOOL_ORDER_FORECAST", ordering)
        self.assertIn('std::string(qa_override) != "0"', ordering)

    def test_klipper_ratio_default_and_conditional(self):
        h = (ROOT / "src/libslic3r/PrintConfig.hpp").read_text(encoding="utf-8")
        cpp = (ROOT / "src/libslic3r/PrintConfig.cpp").read_text(encoding="utf-8")
        writer = (ROOT / "src/libslic3r/GCodeWriter.cpp").read_text(encoding="utf-8")
        self.assertIn("((ConfigOptionBool,                klipper_emit_minimum_cruise_ratio))",h)
        section = cpp.split('this->add("klipper_emit_minimum_cruise_ratio", coBool)',1)[1].split('this->add(',1)[0]
        self.assertIn("ConfigOptionBool(true)",section)
        self.assertIn("if (emit_minimum_cruise_ratio)",writer)
        self.assertIn("this->config.klipper_emit_minimum_cruise_ratio.value);",writer)
        tower = (ROOT / "src/libslic3r/GCode/WipeTower.cpp").read_text(encoding="utf-8")
        self.assertIn("m_klipper_emit_minimum_cruise_ratio",tower)
        self.assertIn('gcode += " MINIMUM_CRUISE_RATIO=";',writer)

    def test_forecast_off_validator_uses_supported_filuna_source_label(self):
        proof = (ROOT / "lab/filuna_u1_native_fourtool_proof.py").read_text(encoding="utf-8")
        validator = (ROOT / "lab/snapmaker_spatial_gcode_validator.py").read_text(encoding="utf-8")
        self.assertIn('if source not in ("official", "filuna", "synthetic"):', validator)
        forecast_call = proof.split("forecast_risk = validate_gcode(", 1)[1].split("\n                )", 1)[0]
        self.assertIn('source="filuna"', forecast_call)
        self.assertNotIn('source="filuna-forecast-off"', proof)


    def test_snapmaker_u1_klipper_speed_override_backup_restore_is_scoped(self):
        header = (ROOT / "src/libslic3r/GCode/WipeTower2.hpp").read_text(encoding="utf-8")
        tower = (ROOT / "src/libslic3r/GCode/WipeTower2.cpp").read_text(encoding="utf-8")
        self.assertIn("std::string      m_printer_model", header)
        self.assertIn("m_printer_model(config.printer_model.value)", tower)
        self.assertIn("const std::string& printer_model", tower)
        self.assertIn("m_printer_model(printer_model)", tower)
        self.assertIn('boost::icontains(m_printer_model, "Snapmaker")', tower)
        self.assertIn('boost::icontains(m_printer_model, "U1")', tower)
        self.assertIn("gcfMarlinFirmware || is_snapmaker_u1()", tower)
        self.assertIn('m_gcode += "M220 B\\\\n";', tower)
        self.assertIn('m_gcode += "M220 R\\\\n";', tower)
        self.assertIn("m_enable_arc_fitting, m_printer_model)", tower)

    def test_native_cxx_job_requires_one_gcode_for_each_experiment(self):
        workflow = (ROOT / ".github/workflows/filuna-u1-native-fourtool-proof.yml").read_text(encoding="utf-8")
        self.assertIn('test "${#case_files[@]}" -eq 1', workflow)
        self.assertIn('test "${#gcodes[@]}" -eq 2', workflow)

class NativeParityGateContracts(unittest.TestCase):
    def test_both_oem_variants_are_required(self):
        result = evaluate_parity_gate(
            {"identical": True}, {"identical": False}, True, True, True
        )
        self.assertFalse(result["passed"])

    def test_all_four_object_definitions_must_match(self):
        result = evaluate_parity_gate(
            {"identical": True}, {"identical": True}, False, True, True
        )
        self.assertFalse(result["passed"])

    def test_differences_must_be_exhaustively_classified_and_authorized(self):
        for classified, authorized in ((False, False), (True, False), (False, True)):
            result = evaluate_parity_gate(
                {"identical": False}, {"identical": False}, True, classified, authorized
            )
            self.assertFalse(result["passed"])

    def test_pass_requires_every_gate(self):
        result = evaluate_parity_gate(
            {"identical": True}, {"identical": True}, True, True, True
        )
        self.assertTrue(result["passed"])


if __name__ == "__main__":
    unittest.main()
