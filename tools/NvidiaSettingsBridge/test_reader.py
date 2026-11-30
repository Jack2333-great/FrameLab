import unittest
from reader import extract_settings, select_application


class ReaderTest(unittest.TestCase):
    def test_current_values_and_driver_separation(self):
        cached = {"state": {"profileAC": {
            "targetSettings": [{"name": "Model Detail", "value": "Very High", "type": "ENUM"},
                               {"name": "Vertical Sync", "value": "Off", "type": "DRIVER_ENUM"}],
            "settingsSets": [[{"name": "Model Detail", "value": "Low", "type": "ENUM"}]],
        }}, "translationData": {"zh_CN": {"Model Detail": {
            "nameTranslation": "模型细节", "values": {"Very High": {"valueTranslation": "非常高"}}}}}}
        game, driver = extract_settings(cached, "profileAC")
        self.assertEqual(game, [{"key": "Model Detail", "label": "模型细节", "value": "Very High", "displayValue": "非常高"}])
        self.assertEqual(driver[0]["key"], "Vertical Sync")

    def test_recommendations_do_not_create_current_values(self):
        self.assertEqual(extract_settings({"state": {"profileAC": {"settingsSets": [[{"name": "Resolution", "value": "3840x2160"}]]}}}, "profileAC"), ([], []))

    def test_full_path_and_unique_install_directory(self):
        first = {"Application": {"DetectedFiles": ["D:/Games/A/bin/game.exe"], "InstallDirectory": "D:/Games/A"}}
        second = {"Application": {"DetectedFiles": ["D:/Games/B/game.exe"], "InstallDirectory": "D:/Games/B"}}
        catalog = {"Applications": [first, second]}
        self.assertIs(select_application(catalog, "D:/Games/A/bin/game.exe"), first)
        self.assertIs(select_application(catalog, "D:/Games/A/bin/game-new.exe"), first)
        self.assertIsNone(select_application(catalog, "D:/Other/game.exe"))
        self.assertIsNone(select_application({"Applications": [first, first]}, "D:/Games/A/bin/game.exe"))


if __name__ == "__main__":
    unittest.main()
