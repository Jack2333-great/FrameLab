using System.Buffers.Binary;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace FrameLab.HardwareSensorBridge;

internal sealed class WindowsPackagePower : IDisposable
{
    private static readonly Guid EnergyMeterInterface = new("45bd8344-7ed6-49cf-a440-c276c933b053");
    private const uint GetVersion = 0x224000;
    private const uint GetMetadataSize = 0x224004;
    private const uint GetMetadata = 0x224008;
    private const uint GetMeasurement = 0x22400c;
    private const int MeasurementSize = 16;

    private SafeFileHandle? meter;
    private byte[]? measurements;
    private int packageOffset;
    private ulong previousEnergy;
    private ulong previousTime;
    private long nextDiscovery;

    public float? Sample()
    {
        if (meter is null)
        {
            long now = Environment.TickCount64;
            if (now < nextDiscovery) return null;
            nextDiscovery = now + 10_000;
            Discover();
        }
        if (meter is null || measurements is null) return null;
        if (!Read(meter, GetMeasurement, measurements, out uint returned) || returned != measurements.Length)
        {
            Close();
            return null;
        }

        ulong energy = BinaryPrimitives.ReadUInt64LittleEndian(measurements.AsSpan(packageOffset, 8));
        ulong time = BinaryPrimitives.ReadUInt64LittleEndian(measurements.AsSpan(packageOffset + 8, 8));
        double watts = 0;
        // EMI 返回 pWh 与 100 ns。两个累积值的差分别换算为焦耳和秒。
        if (previousTime != 0 && time > previousTime && energy >= previousEnergy)
            watts = 0.036 * (energy - previousEnergy) / (time - previousTime);
        previousTime = time;
        previousEnergy = energy;
        return watts is > 0 and <= 1000 ? (float)watts : null;
    }

    private void Discover()
    {
        Guid deviceClass = EnergyMeterInterface;
        if (CM_Get_Device_Interface_List_Size(out uint length, ref deviceClass, null, 0) != 0
            || length is <= 1 or > 32768)
            return;
        var list = new char[length];
        if (CM_Get_Device_Interface_List(ref deviceClass, null, list, length, 0) != 0)
            return;

        foreach (string path in new string(list).Split('\0', StringSplitOptions.RemoveEmptyEntries))
        {
            SafeFileHandle candidate = CreateFile(path, 0x80000000, 3, IntPtr.Zero, 3, 0, IntPtr.Zero);
            if (!candidate.IsInvalid && TryReadPackageChannel(candidate, out int index, out int count))
            {
                if (meter is not null)
                {
                    // 多个封装电表无法唯一归到当前 CPU。
                    candidate.Dispose();
                    Close();
                    return;
                }
                meter = candidate;
                packageOffset = index * MeasurementSize;
                measurements = new byte[count * MeasurementSize];
            }
            else
                candidate.Dispose();
        }
    }

    private static bool TryReadPackageChannel(SafeFileHandle handle, out int packageIndex, out int channelCount)
    {
        packageIndex = -1;
        channelCount = 0;
        var version = new byte[2];
        var size = new byte[4];
        if (!Read(handle, GetVersion, version, out uint versionBytes) || versionBytes != version.Length
            || BinaryPrimitives.ReadUInt16LittleEndian(version) != 2
            || !Read(handle, GetMetadataSize, size, out uint sizeBytes) || sizeBytes != size.Length)
            return false;

        uint metadataSize = BinaryPrimitives.ReadUInt32LittleEndian(size);
        const int channelsOffset = 68;
        if (metadataSize is < channelsOffset or > 65536) return false;
        var metadata = new byte[metadataSize];
        if (!Read(handle, GetMetadata, metadata, out uint returned) || returned != metadata.Length) return false;
        channelCount = BinaryPrimitives.ReadUInt16LittleEndian(metadata.AsSpan(channelsOffset - 2, 2));
        if (channelCount is <= 0 or > 256) return false;

        int offset = channelsOffset;
        for (int index = 0; index < channelCount; ++index)
        {
            const int channelHeaderSize = 6;
            if (offset + channelHeaderSize > metadata.Length) return false;
            uint unit = BinaryPrimitives.ReadUInt32LittleEndian(metadata.AsSpan(offset, 4));
            int length = BinaryPrimitives.ReadUInt16LittleEndian(metadata.AsSpan(offset + 4, 2));
            offset += channelHeaderSize;
            if (length < 2 || length % 2 != 0 || offset + length > metadata.Length) return false;
            string name = Encoding.Unicode.GetString(metadata, offset, length).TrimEnd('\0');
            if (unit == 0 && name.Equals("RAPL_Package0_PKG", StringComparison.OrdinalIgnoreCase))
            {
                if (packageIndex >= 0) return false;
                packageIndex = index;
            }
            offset += length;
        }
        return packageIndex >= 0;
    }

    private void Close()
    {
        meter?.Dispose();
        meter = null;
        measurements = null;
        previousTime = previousEnergy = 0;
    }

    public void Dispose() => Close();

    private static bool Read(SafeFileHandle handle, uint code, byte[] result, out uint length) =>
        DeviceIoControl(handle, code, IntPtr.Zero, 0, result, (uint)result.Length, out length, IntPtr.Zero);

    [DllImport("cfgmgr32.dll", EntryPoint = "CM_Get_Device_Interface_List_SizeW", CharSet = CharSet.Unicode)]
    private static extern uint CM_Get_Device_Interface_List_Size(out uint length, ref Guid deviceClass, string? device, uint flags);

    [DllImport("cfgmgr32.dll", EntryPoint = "CM_Get_Device_Interface_ListW", CharSet = CharSet.Unicode)]
    private static extern uint CM_Get_Device_Interface_List(ref Guid deviceClass, string? device, [Out] char[] buffer, uint length, uint flags);

    [DllImport("kernel32.dll", EntryPoint = "CreateFileW", CharSet = CharSet.Unicode)]
    private static extern SafeFileHandle CreateFile(string path, uint access, uint share, IntPtr security, uint creation,
        uint attributes, IntPtr template);

    [DllImport("kernel32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool DeviceIoControl(SafeFileHandle handle, uint code, IntPtr input, uint inputSize,
        [Out] byte[] output, uint outputSize, out uint returned, IntPtr overlapped);
}
