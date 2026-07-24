"""Minimal Windows HID access via ctypes.

Deliberately dependency-free: the probe harness needs feature-report get/set and
report-descriptor capabilities, all of which hid.dll exposes directly. Pulling in
a binary wheel (hidapi/pywinusb) would buy nothing and add a setup step.

Only the subset of the API the probe actually needs is bound here.
"""

from __future__ import annotations

import ctypes
import re
from ctypes import wintypes
from dataclasses import dataclass
from typing import Iterator

setupapi = ctypes.WinDLL("setupapi", use_last_error=True)
hid = ctypes.WinDLL("hid", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

INVALID_HANDLE_VALUE = wintypes.HANDLE(-1).value

GENERIC_READ = 0x80000000
GENERIC_WRITE = 0x40000000
FILE_SHARE_READ = 0x00000001
FILE_SHARE_WRITE = 0x00000002
OPEN_EXISTING = 3

DIGCF_PRESENT = 0x00000002
DIGCF_DEVICEINTERFACE = 0x00000010

ERROR_NO_MORE_ITEMS = 259


class GUID(ctypes.Structure):
    _fields_ = [
        ("Data1", wintypes.DWORD),
        ("Data2", wintypes.WORD),
        ("Data3", wintypes.WORD),
        ("Data4", ctypes.c_ubyte * 8),
    ]


class SP_DEVICE_INTERFACE_DATA(ctypes.Structure):
    _fields_ = [
        ("cbSize", wintypes.DWORD),
        ("InterfaceClassGuid", GUID),
        ("Flags", wintypes.DWORD),
        ("Reserved", ctypes.POINTER(ctypes.c_ulong)),
    ]


class HIDD_ATTRIBUTES(ctypes.Structure):
    _fields_ = [
        ("Size", ctypes.c_ulong),
        ("VendorID", ctypes.c_ushort),
        ("ProductID", ctypes.c_ushort),
        ("VersionNumber", ctypes.c_ushort),
    ]


class HIDP_CAPS(ctypes.Structure):
    _fields_ = [
        ("Usage", ctypes.c_ushort),
        ("UsagePage", ctypes.c_ushort),
        ("InputReportByteLength", ctypes.c_ushort),
        ("OutputReportByteLength", ctypes.c_ushort),
        ("FeatureReportByteLength", ctypes.c_ushort),
        ("Reserved", ctypes.c_ushort * 17),
        ("NumberLinkCollectionNodes", ctypes.c_ushort),
        ("NumberInputButtonCaps", ctypes.c_ushort),
        ("NumberInputValueCaps", ctypes.c_ushort),
        ("NumberInputDataIndices", ctypes.c_ushort),
        ("NumberOutputButtonCaps", ctypes.c_ushort),
        ("NumberOutputValueCaps", ctypes.c_ushort),
        ("NumberOutputDataIndices", ctypes.c_ushort),
        ("NumberFeatureButtonCaps", ctypes.c_ushort),
        ("NumberFeatureValueCaps", ctypes.c_ushort),
        ("NumberFeatureDataIndices", ctypes.c_ushort),
    ]


setupapi.SetupDiGetClassDevsW.argtypes = [
    ctypes.POINTER(GUID), wintypes.LPCWSTR, wintypes.HWND, wintypes.DWORD]
setupapi.SetupDiGetClassDevsW.restype = wintypes.HANDLE

setupapi.SetupDiEnumDeviceInterfaces.argtypes = [
    wintypes.HANDLE, ctypes.c_void_p, ctypes.POINTER(GUID), wintypes.DWORD,
    ctypes.POINTER(SP_DEVICE_INTERFACE_DATA)]
setupapi.SetupDiEnumDeviceInterfaces.restype = wintypes.BOOL

setupapi.SetupDiGetDeviceInterfaceDetailW.argtypes = [
    wintypes.HANDLE, ctypes.POINTER(SP_DEVICE_INTERFACE_DATA), ctypes.c_void_p,
    wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p]
setupapi.SetupDiGetDeviceInterfaceDetailW.restype = wintypes.BOOL

setupapi.SetupDiDestroyDeviceInfoList.argtypes = [wintypes.HANDLE]
setupapi.SetupDiDestroyDeviceInfoList.restype = wintypes.BOOL

hid.HidD_GetHidGuid.argtypes = [ctypes.POINTER(GUID)]
hid.HidD_GetHidGuid.restype = None

hid.HidD_GetAttributes.argtypes = [wintypes.HANDLE, ctypes.POINTER(HIDD_ATTRIBUTES)]
hid.HidD_GetAttributes.restype = wintypes.BOOLEAN

hid.HidD_GetPreparsedData.argtypes = [wintypes.HANDLE, ctypes.POINTER(ctypes.c_void_p)]
hid.HidD_GetPreparsedData.restype = wintypes.BOOLEAN

hid.HidD_FreePreparsedData.argtypes = [ctypes.c_void_p]
hid.HidD_FreePreparsedData.restype = wintypes.BOOLEAN

hid.HidP_GetCaps.argtypes = [ctypes.c_void_p, ctypes.POINTER(HIDP_CAPS)]
hid.HidP_GetCaps.restype = ctypes.c_long

for _name in ("HidD_GetProductString", "HidD_GetManufacturerString", "HidD_GetSerialNumberString"):
    _fn = getattr(hid, _name)
    _fn.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_ulong]
    _fn.restype = wintypes.BOOLEAN

hid.HidD_SetFeature.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_ulong]
hid.HidD_SetFeature.restype = wintypes.BOOLEAN

hid.HidD_GetFeature.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_ulong]
hid.HidD_GetFeature.restype = wintypes.BOOLEAN

hid.HidD_SetOutputReport.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_ulong]
hid.HidD_SetOutputReport.restype = wintypes.BOOLEAN

kernel32.CreateFileW.argtypes = [
    wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
    wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
kernel32.CreateFileW.restype = wintypes.HANDLE

kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
kernel32.CloseHandle.restype = wintypes.BOOL


_PATH_FIELD_RE = re.compile(
    r"vid_(?P<vid>[0-9a-f]{4})&pid_(?P<pid>[0-9a-f]{4})"
    r"(?:&mi_(?P<mi>[0-9a-f]{2}))?", re.IGNORECASE)
_COL_RE = re.compile(r"&col(?P<col>[0-9a-f]{2})", re.IGNORECASE)


@dataclass
class HidInterface:
    """One HID top-level collection, as Windows exposes it."""

    path: str
    vendor_id: int
    product_id: int
    version: int
    usage_page: int
    usage: int
    input_len: int
    output_len: int
    feature_len: int
    manufacturer: str = ""
    product: str = ""
    serial: str = ""
    interface_number: int | None = None
    collection: int | None = None
    open_error: int = 0
    caps_error: int = 0

    @property
    def is_vendor_defined(self) -> bool:
        # 0xFF00-0xFFFF is the vendor-defined usage page range; Razer's control
        # interface always lives here, never on a standard page.
        return 0xFF00 <= self.usage_page <= 0xFFFF

    def describe(self) -> str:
        mi = "--" if self.interface_number is None else f"{self.interface_number:02X}"
        col = "--" if self.collection is None else f"{self.collection:02X}"
        return (
            f"{self.vendor_id:04X}:{self.product_id:04X} MI_{mi} COL{col}  "
            f"usage_page=0x{self.usage_page:04X} usage=0x{self.usage:04X}  "
            f"in={self.input_len:<4} out={self.output_len:<4} feat={self.feature_len:<4}"
        )


def _read_string(handle: int, fn) -> str:
    buf = ctypes.create_unicode_buffer(256)
    if not fn(handle, buf, ctypes.sizeof(buf)):
        return ""
    return buf.value


def _open(path: str, access: int) -> int:
    return kernel32.CreateFileW(
        path, access, FILE_SHARE_READ | FILE_SHARE_WRITE, None,
        OPEN_EXISTING, 0, None)


def open_device(path: str, writable: bool = True) -> int:
    """Open a HID collection, raising OSError on failure."""
    access = (GENERIC_READ | GENERIC_WRITE) if writable else 0
    handle = _open(path, access)
    if handle == INVALID_HANDLE_VALUE:
        err = ctypes.get_last_error()
        raise OSError(err, f"CreateFileW failed for {path}: {ctypes.FormatError(err)}")
    return handle


def close_device(handle: int) -> None:
    kernel32.CloseHandle(handle)


def _device_paths() -> Iterator[str]:
    guid = GUID()
    hid.HidD_GetHidGuid(ctypes.byref(guid))

    devinfo = setupapi.SetupDiGetClassDevsW(
        ctypes.byref(guid), None, None, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE)
    if devinfo == INVALID_HANDLE_VALUE:
        err = ctypes.get_last_error()
        raise OSError(err, f"SetupDiGetClassDevs failed: {ctypes.FormatError(err)}")

    try:
        index = 0
        while True:
            iface = SP_DEVICE_INTERFACE_DATA()
            iface.cbSize = ctypes.sizeof(SP_DEVICE_INTERFACE_DATA)
            if not setupapi.SetupDiEnumDeviceInterfaces(
                    devinfo, None, ctypes.byref(guid), index, ctypes.byref(iface)):
                if ctypes.get_last_error() == ERROR_NO_MORE_ITEMS:
                    break
                raise OSError(ctypes.get_last_error(), "SetupDiEnumDeviceInterfaces failed")
            index += 1

            required = wintypes.DWORD(0)
            setupapi.SetupDiGetDeviceInterfaceDetailW(
                devinfo, ctypes.byref(iface), None, 0, ctypes.byref(required), None)
            if required.value == 0:
                continue

            buf = ctypes.create_string_buffer(required.value)
            # SP_DEVICE_INTERFACE_DETAIL_DATA_W is a variable-length struct; cbSize
            # must be the size of the *fixed* header (DWORD + one WCHAR, padded),
            # not the size of the allocation.
            cbsize = 8 if ctypes.sizeof(ctypes.c_void_p) == 8 else 6
            ctypes.memmove(buf, ctypes.byref(wintypes.DWORD(cbsize)), ctypes.sizeof(wintypes.DWORD))
            if not setupapi.SetupDiGetDeviceInterfaceDetailW(
                    devinfo, ctypes.byref(iface), buf, required.value, None, None):
                continue

            yield ctypes.wstring_at(ctypes.addressof(buf) + ctypes.sizeof(wintypes.DWORD))
    finally:
        setupapi.SetupDiDestroyDeviceInfoList(devinfo)


def enumerate_interfaces(vendor_id: int | None = None,
                         product_id: int | None = None) -> list[HidInterface]:
    """List HID top-level collections, optionally filtered by VID/PID.

    Filtering happens on the device path before opening a handle, so an unrelated
    device that is held exclusively by another process is never touched.
    """
    found: list[HidInterface] = []

    for path in _device_paths():
        m = _PATH_FIELD_RE.search(path)
        if not m:
            continue
        path_vid = int(m.group("vid"), 16)
        path_pid = int(m.group("pid"), 16)
        if vendor_id is not None and path_vid != vendor_id:
            continue
        if product_id is not None and path_pid != product_id:
            continue

        mi = m.group("mi")
        col_m = _COL_RE.search(path)
        iface = HidInterface(
            path=path,
            vendor_id=path_vid,
            product_id=path_pid,
            version=0,
            usage_page=0,
            usage=0,
            input_len=0,
            output_len=0,
            feature_len=0,
            interface_number=int(mi, 16) if mi else None,
            collection=int(col_m.group("col"), 16) if col_m else None,
        )

        # Try read/write first; fall back to a query-only handle (access 0), which
        # still answers capabilities even when something else holds the device.
        handle = _open(path, GENERIC_READ | GENERIC_WRITE)
        if handle == INVALID_HANDLE_VALUE:
            iface.open_error = ctypes.get_last_error()
            handle = _open(path, 0)
            if handle == INVALID_HANDLE_VALUE:
                found.append(iface)
                continue

        try:
            attrs = HIDD_ATTRIBUTES()
            attrs.Size = ctypes.sizeof(HIDD_ATTRIBUTES)
            if hid.HidD_GetAttributes(handle, ctypes.byref(attrs)):
                iface.vendor_id = attrs.VendorID
                iface.product_id = attrs.ProductID
                iface.version = attrs.VersionNumber

            preparsed = ctypes.c_void_p()
            if hid.HidD_GetPreparsedData(handle, ctypes.byref(preparsed)):
                try:
                    caps = HIDP_CAPS()
                    status = hid.HidP_GetCaps(preparsed, ctypes.byref(caps))
                    if status == 0x00110000:  # HIDP_STATUS_SUCCESS
                        iface.usage_page = caps.UsagePage
                        iface.usage = caps.Usage
                        iface.input_len = caps.InputReportByteLength
                        iface.output_len = caps.OutputReportByteLength
                        iface.feature_len = caps.FeatureReportByteLength
                    else:
                        iface.caps_error = status
                finally:
                    hid.HidD_FreePreparsedData(preparsed)

            iface.manufacturer = _read_string(handle, hid.HidD_GetManufacturerString)
            iface.product = _read_string(handle, hid.HidD_GetProductString)
            iface.serial = _read_string(handle, hid.HidD_GetSerialNumberString)
        finally:
            kernel32.CloseHandle(handle)

        found.append(iface)

    return found


def set_feature(handle: int, data: bytes) -> None:
    """HidD_SetFeature. `data` must start with the report ID byte."""
    buf = ctypes.create_string_buffer(data, len(data))
    if not hid.HidD_SetFeature(handle, buf, len(data)):
        err = ctypes.get_last_error()
        raise OSError(err, f"HidD_SetFeature failed: {ctypes.FormatError(err)}")


def get_feature(handle: int, length: int, report_id: int = 0) -> bytes:
    """HidD_GetFeature. Returns `length` bytes including the leading report ID."""
    buf = ctypes.create_string_buffer(length)
    buf[0] = report_id
    if not hid.HidD_GetFeature(handle, buf, length):
        err = ctypes.get_last_error()
        raise OSError(err, f"HidD_GetFeature failed: {ctypes.FormatError(err)}")
    return bytes(buf.raw[:length])
