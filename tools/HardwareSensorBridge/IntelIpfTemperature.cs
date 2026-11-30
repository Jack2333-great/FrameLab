using System.Management;
using System.Runtime.InteropServices;

namespace FrameLab.HardwareSensorBridge;

internal sealed class IntelIpfTemperature : IDisposable
{
    public const string SensorName = "CPU Temperature (Intel IPF)";

    // 当前仅识别在机械革命 YAOSHI / 275HX 实机验证过的处理器参与者及其温度通道。
    // 其它机型或通道没有同样的归属保证，不能用最热的 WMI 温度代替 CPU 温度。
    private const string ProcessorParticipant = @"PCI\VEN_8086&DEV_AD03&SUBSYS_50001D05&REV_";
    private const string TemperatureChannel = "_3";

    private readonly ManagementObjectSearcher searcher = new(@"root\wmi",
        "SELECT InstanceName, Active, Temperature FROM EsifDeviceInformation",
        new System.Management.EnumerationOptions { Rewindable = false, Timeout = TimeSpan.FromMilliseconds(250) });
    private long nextPoll;
    private float? value;

    public float? Sample()
    {
        long now = Environment.TickCount64;
        if (now < nextPoll) return value;
        nextPoll = now + 1000;
        value = null;

        try
        {
            using var readings = searcher.Get();
            foreach (ManagementBaseObject reading in readings)
            {
                using (reading)
                {
                    if (reading["Active"] is true && reading["InstanceName"] is string instance
                        && instance.StartsWith(ProcessorParticipant, StringComparison.OrdinalIgnoreCase)
                        && instance.EndsWith(TemperatureChannel, StringComparison.Ordinal)
                        && reading["Temperature"] is uint celsius && celsius is > 0 and <= 150)
                    {
                        if (value.HasValue) return value = null; // 同一通道出现多个设备时无法唯一归属。
                        value = celsius;
                    }
                }
            }
        }
        catch (Exception error) when (error is ManagementException or UnauthorizedAccessException or COMException)
        {
            // 固件/驱动未提供 WMI 类，或当前令牌无法读取时，保留缺测并继续其它指标。
            value = null;
            nextPoll = Environment.TickCount64 + 5000;
        }

        return value;
    }

    public void Dispose() => searcher.Dispose();
}
