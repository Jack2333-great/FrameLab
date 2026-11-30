"""NVIDIA App 本地画质缓存的只读辅助程序；不加载游戏、不调用优化接口。"""
import argparse
import contextlib
from datetime import datetime, timezone
import io
import json
import os
from pathlib import Path
import sys

FORMAT = "frame-lab-nvapp-cache-v1"


def normalized_id(value):
    return str(value).removesuffix(".0")


def path_key(path):
    return os.path.normcase(os.path.normpath(str(path)))


def array(value):
    return value.values if hasattr(value, "values") and not isinstance(value, dict) else value


def select_application(catalog, executable):
    """优先完整 exe 路径；启动器/游戏版本更名时可用唯一最深安装目录，不按相似名称猜。"""
    matches = []
    installations = []
    for application in catalog.get("Applications", []):
        info = application.get("Application", {})
        detected = [entry for entry in info.get("DetectedFiles", []) if isinstance(entry, str) and entry.lower().endswith(".exe")]
        if any(path_key(entry) == path_key(executable) for entry in detected):
            matches.append(application)
        install = info.get("InstallDirectory", "")
        if isinstance(install, str) and len(Path(install).parts) >= 3:
            root = path_key(install).rstrip("/\\")
            if path_key(executable).startswith(root + os.sep):
                installations.append((len(root), application))
    if matches:
        return matches[0] if len(matches) == 1 else None
    if installations:
        longest = max(length for length, _ in installations)
        matches = [app for length, app in installations if length == longest]
    return matches[0] if len(matches) == 1 else None


def read_ops_cache(source):
    # 延迟导入：未安装 NvApp/没有匹配游戏时无需扫描数据库或加载解码器。
    from dfindexeddb.leveldb import record as leveldb
    from dfindexeddb.indexeddb.chromium import record as indexeddb

    newest = {}
    scanned = 0
    with contextlib.redirect_stderr(io.StringIO()):
        for raw in leveldb.FolderReader(source).GetRecords(use_manifest=True):
            scanned += 1
            if scanned > 200000:
                raise ValueError("cache_record_limit")
            if raw.recovered:
                continue
            entry = indexeddb.ChromiumIndexedDBRecord.FromLevelDBRecord(raw, parse_value=False, load_blobs=False)
            if not entry.is_key_filterable or not entry.MatchesKey("OpsState"):
                continue
            identity = (entry.database_id, entry.object_store_id)
            if identity not in newest or entry.sequence_number > newest[identity][0]:
                newest[identity] = (entry.sequence_number, raw)
    if len(newest) != 1:
        raise ValueError("cache_source_not_unique")
    sequence, raw = next(iter(newest.values()))
    blob_reader = indexeddb.BlobFolderReader(Path(str(source).replace(".leveldb", ".blob")))
    parsed = indexeddb.ChromiumIndexedDBRecord.FromLevelDBRecord(
        raw, parse_value=True, load_blobs=True, blob_folder_reader=blob_reader)
    payload = parsed.blobs[0][1] if parsed.blobs else array(parsed.value)
    if not isinstance(payload, dict):
        raise ValueError("cache_value_not_map")
    blob_path = Path(parsed.blobs[0][0]) if parsed.blobs else Path(raw.path)
    return {normalized_id(key): value for key, value in payload.items()}, sequence, blob_path


def extract_settings(cached, profile_name):
    """只取当前值 targetSettings；settingsSets/recommendation 从不参与输出。"""
    profile = cached.get("state", {}).get(profile_name, {})
    translations = cached.get("translationData", {}).get("zh_CN", {})
    settings, driver = [], []
    for item in array(profile.get("targetSettings", [])):
        name, value, kind = item.get("name"), item.get("value"), item.get("type")
        if not all(isinstance(part, str) for part in (name, value, kind)):
            continue
        if not name or not value or len(name) > 160 or len(value) > 512:
            continue
        translation = translations.get(name, {})
        label = translation.get("nameTranslation", name)
        display_value = translation.get("values", {}).get(value, {}).get("valueTranslation", value)
        if not isinstance(label, str) or not label or len(label) > 160:
            label = name
        if not isinstance(display_value, str) or len(display_value) > 512:
            display_value = value
        row = {"key": name, "label": label, "value": value, "displayValue": display_value}
        (driver if kind.startswith("DRIVER_") else settings).append(row)
    if len(settings) > 128 or len(driver) > 64:
        raise ValueError("cache_settings_limit")
    if len({row["key"] for row in settings}) != len(settings):
        raise ValueError("cache_duplicate_setting")
    return sorted(settings, key=lambda row: row["key"]), sorted(driver, key=lambda row: row["key"])


def inspect(local_app_data, executable):
    root = Path(local_app_data) / "NVIDIA Corporation/NVIDIA app"
    catalog_path = root / "NvBackend/ApplicationStorage.json"
    result = {"format": FORMAT, "status": "unavailable", "gameSettings": [], "driverSettings": []}
    if not catalog_path.is_file() or catalog_path.stat().st_size > 4 * 1024 * 1024:
        return result
    with catalog_path.open("r", encoding="utf-8-sig") as stream:
        application = select_application(json.load(stream), executable)
    if not application:
        return result
    source = root / "CefCache/Default/IndexedDB/https_nvfile_0.indexeddb.leveldb"
    if not source.is_dir():
        return result
    # 不打开 LevelDB 原生引擎，因其可能获取写锁/修复日志；仅使用二进制只读解析器。
    cache, sequence, blob = read_ops_cache(source)
    cached = cache.get(normalized_id(application["LocalId"]))
    if not cached:
        return result
    power = cached.get("state", {}).get("currentPowerMode")
    profile = {"AC": "profileAC", "DC": "profileDC"}.get(power)
    if not profile:
        return result
    settings, driver = extract_settings(cached, profile)
    if not settings:
        return result
    return {
        "format": FORMAT, "status": "ready", "game": application["Application"]["DisplayName"],
        "gameSettings": settings, "driverSettings": driver,
        "cacheTime": datetime.fromtimestamp(blob.stat().st_mtime, timezone.utc).isoformat(timespec="milliseconds"),
        "powerProfile": power, "sequence": sequence,
        "watchPaths": [str(catalog_path), str(source), str(source / "CURRENT"), str(blob)]
                      + [str(path) for path in list(source.glob("*.log"))[:32]],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--local-app-data", required=True)
    parser.add_argument("--executable", required=True)
    args = parser.parse_args()
    try:
        result = inspect(args.local_app_data, args.executable)
    except Exception as error:
        # 错误正文可能包含源文件路径/数据；只输出类型，主程序自然回退到配置文件。
        result = {"format": FORMAT, "status": "unavailable", "errorType": type(error).__name__,
                  "gameSettings": [], "driverSettings": []}
    sys.stdout.buffer.write(json.dumps(result, ensure_ascii=False, separators=(",", ":")).encode("utf-8"))


if __name__ == "__main__":
    main()
