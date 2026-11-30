using System.Text.Json;
using System.Runtime.InteropServices;
using LibreHardwareMonitor.Hardware;

[assembly: DefaultDllImportSearchPaths(DllImportSearchPath.System32)]

namespace FrameLab.HardwareSensorBridge;

internal sealed class UpdateVisitor : IVisitor
{
    public void VisitComputer(IComputer computer) => computer.Traverse(this);

    public void VisitHardware(IHardware hardware)
    {
        hardware.Update();
        foreach (IHardware child in hardware.SubHardware)
            child.Accept(this);
    }

    public void VisitSensor(ISensor sensor) { }
    public void VisitParameter(IParameter parameter) { }
}

internal static class Program
{
    private static volatile bool running = true;

    private static string UnitFor(SensorType type) => type switch
    {
        SensorType.Voltage => "V",
        SensorType.Clock => "MHz",
        SensorType.Temperature => "°C",
        SensorType.Load => "%",
        SensorType.Frequency => "Hz",
        SensorType.Fan => "RPM",
        SensorType.Flow => "L/h",
        SensorType.Control => "%",
        SensorType.Level => "%",
        SensorType.Power => "W",
        SensorType.Data => "GB",
        SensorType.SmallData => "MB",
        SensorType.Throughput => "B/s",
        SensorType.TimeSpan => "s",
        SensorType.Energy => "mWh",
        SensorType.Noise => "dBA",
        SensorType.Humidity => "%",
        _ => string.Empty
    };

    private static IEnumerable<IHardware> Flatten(IEnumerable<IHardware> roots)
    {
        foreach (IHardware hardware in roots)
        {
            yield return hardware;
            foreach (IHardware child in Flatten(hardware.SubHardware))
                yield return child;
        }
    }

    private sealed class ProcessorFrequency : IDisposable
    {
        private IntPtr query, counter;

        [StructLayout(LayoutKind.Sequential)]
        private struct FormattedValue { public uint Status; public double Value; }

        [DllImport("pdh.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern uint PdhOpenQueryW(string? dataSource, UIntPtr userData, out IntPtr query);
        [DllImport("pdh.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern uint PdhAddEnglishCounterW(IntPtr query, string path, UIntPtr userData, out IntPtr counter);
        [DllImport("pdh.dll", ExactSpelling = true)]
        private static extern uint PdhCollectQueryData(IntPtr query);
        [DllImport("pdh.dll", ExactSpelling = true)]
        private static extern uint PdhGetFormattedCounterValue(IntPtr counter, uint format, IntPtr type, out FormattedValue result);
        [DllImport("pdh.dll", ExactSpelling = true)]
        private static extern uint PdhCloseQuery(IntPtr query);

        public ProcessorFrequency()
        {
            if (PdhOpenQueryW(null, UIntPtr.Zero, out query) == 0
                && PdhAddEnglishCounterW(query, @"\Processor Information(_Total)\Actual Frequency", UIntPtr.Zero, out counter) == 0)
                PdhCollectQueryData(query);
        }

        public float? Sample()
        {
            const uint FormatDouble = 0x00000200;
            if (counter == IntPtr.Zero || PdhCollectQueryData(query) != 0
                || PdhGetFormattedCounterValue(counter, FormatDouble, IntPtr.Zero, out var result) != 0
                || result.Status > 1 || !double.IsFinite(result.Value) || result.Value <= 0 || result.Value > 20000)
                return null;
            return (float)result.Value;
        }

        public void Dispose()
        {
            if (query != IntPtr.Zero) PdhCloseQuery(query);
            query = counter = IntPtr.Zero;
        }
    }

    private static object BuildSnapshot(Computer computer, float? cpuFrequency, IntelIpfTemperature platformTemperature,
        WindowsPackagePower packagePower)
    {
        var sensors = Flatten(computer.Hardware)
            .SelectMany(hardware => hardware.Sensors.Select(sensor => new
            {
                id = sensor.Identifier.ToString(),
                hardwareId = hardware.Identifier.ToString(),
                hardwareName = hardware.Name,
                hardwareType = hardware.HardwareType.ToString(),
                name = sensor.Name,
                sensorType = sensor.SensorType.ToString(),
                unit = UnitFor(sensor.SensorType),
                value = Finite(sensor.Value),
                min = Finite(sensor.Min),
                max = Finite(sensor.Max)
            }))
            // 无值的传感器仍进入目录，Qt 可以显示“暂不可用”而不是误删用户配置。
            .OrderBy(sensor => sensor.hardwareType)
            .ThenBy(sensor => sensor.hardwareName)
            .ThenBy(sensor => sensor.sensorType)
            .ThenBy(sensor => sensor.name)
            .ToList();

        // 系统性能计数器提供瞬时实际读数，CPU 标称频率和 ACPI 热区不能代替真实硬件指标。
        // 此计数器是系统汇总，只有识别到一个 CPU 设备时才归到该设备。
        var cpus = computer.Hardware.Where(hardware => hardware.HardwareType == HardwareType.Cpu).ToArray();
        if (cpus.Length == 1 && cpus[0].Identifier.ToString().StartsWith("/intelcpu/", StringComparison.Ordinal))
        {
            var cpu = cpus[0];
            var id = cpu.Identifier.ToString();
            var powerIndex = sensors.FindIndex(sensor => sensor.hardwareId == id && sensor.sensorType == "Power"
                && sensor.name == "CPU Package");
            if (powerIndex < 0 || sensors[powerIndex].value is not (> 0 and <= 1000))
            {
                var watts = packagePower.Sample();
                if (powerIndex >= 0)
                    sensors[powerIndex] = sensors[powerIndex] with { value = watts, min = null, max = null };
                else
                    sensors.Add(new
                    {
                        id = id + "/power/rapl-package",
                        hardwareId = id,
                        hardwareName = cpu.Name,
                        hardwareType = "Cpu",
                        name = "CPU Package",
                        sensorType = "Power",
                        unit = "W",
                        value = watts,
                        min = (float?)null,
                        max = (float?)null
                    });
            }
            var index = sensors.FindIndex(sensor => sensor.hardwareId == id && sensor.sensorType == "Temperature"
                && sensor.name == "CPU Package");
            if ((index < 0 || sensors[index].value is not (> 0 and <= 150)) && platformTemperature.Sample() is float celsius)
            {
                // 已选的 RTSS 指标保留原 ID；名称标明来自 Intel IPF，CPU Package 仅用于明确的封装通道。
                if (index >= 0)
                    sensors[index] = sensors[index] with { name = IntelIpfTemperature.SensorName, value = celsius, min = null, max = null };
                else
                    sensors.Add(new
                    {
                        id = id + "/temperature/package",
                        hardwareId = id,
                        hardwareName = cpu.Name,
                        hardwareType = "Cpu",
                        name = IntelIpfTemperature.SensorName,
                        sensorType = "Temperature",
                        unit = "°C",
                        value = (float?)celsius,
                        min = (float?)null,
                        max = (float?)null
                    });
            }
        }
        if (cpus.Length == 1 && cpuFrequency.HasValue)
        {
            var cpu = cpus[0];
            var id = cpu.Identifier.ToString();
            sensors.Add(new
            {
                id = id + "/clock/windows-actual-frequency",
                hardwareId = id,
                hardwareName = cpu.Name,
                hardwareType = "Cpu",
                name = "CPU Actual Frequency",
                sensorType = "Clock",
                unit = "MHz",
                value = cpuFrequency,
                min = (float?)null,
                max = (float?)null
            });
        }

        return new
        {
            type = "snapshot",
            timestampUtc = DateTimeOffset.UtcNow,
            sensors
        };
    }

    private static float? Finite(float? value) => value.HasValue && float.IsFinite(value.Value) ? value : null;

    private static int IntervalFrom(string[] args)
    {
        foreach (string argument in args)
        {
            if (!argument.StartsWith("--interval-ms=", StringComparison.OrdinalIgnoreCase))
                continue;
            if (int.TryParse(argument["--interval-ms=".Length..], out int value))
                return Math.Clamp(value, 200, 5000);
        }
        return 500;
    }

    public static int Main(string[] args)
    {
        bool once = args.Any(value => value.Equals("--once", StringComparison.OrdinalIgnoreCase));
        int intervalMs = IntervalFrom(args);
        Console.CancelKeyPress += (_, eventArgs) =>
        {
            eventArgs.Cancel = true;
            running = false;
        };

        var options = new JsonSerializerOptions { PropertyNamingPolicy = JsonNamingPolicy.CamelCase };
        try
        {
            var computer = new Computer
            {
                IsCpuEnabled = true,
                IsGpuEnabled = true,
                IsMemoryEnabled = true,
                IsMotherboardEnabled = true,
                IsControllerEnabled = true,
                IsNetworkEnabled = true,
                IsStorageEnabled = true
            };
            computer.Open();
            var visitor = new UpdateVisitor();
            using var frequency = new ProcessorFrequency();
            using var platformTemperature = new IntelIpfTemperature();
            using var packagePower = new WindowsPackagePower();

            do
            {
                try
                {
                    computer.Accept(visitor);
                    Console.Out.WriteLine(JsonSerializer.Serialize(BuildSnapshot(computer, frequency.Sample(), platformTemperature, packagePower), options));
                    Console.Out.Flush();
                }
                catch (Exception exception)
                {
                    Console.Error.WriteLine($"传感器刷新失败：{exception.Message}");
                    Console.Error.Flush();
                }

                if (!once && running)
                    Thread.Sleep(intervalMs);
            } while (!once && running);

            computer.Close();
            return 0;
        }
        catch (Exception exception)
        {
            Console.Error.WriteLine($"硬件监控初始化失败：{exception.Message}");
            return 2;
        }
    }
}
