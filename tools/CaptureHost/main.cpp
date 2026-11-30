#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QThread>
#include <QUuid>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#include <shellapi.h>
#include <sddl.h>

// 提权进程只运行随包部署的 PresentMon，输出通过内核管道回到普通权限进程。
namespace {
constexpr DWORD BufferSize = 32768;
constexpr qint64 CaptureLimit = 2LL * 1024 * 1024 * 1024;

class Handle {
public:
    explicit Handle(HANDLE handle) : value(handle) {}
    ~Handle() { if (valid()) CloseHandle(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    bool valid() const { return value && value != INVALID_HANDLE_VALUE; }
    HANDLE get() const { return value; }
private:
    HANDLE value;
};

QString quote(const QString& value)
{
    QString result = "\"";
    int slashes = 0;
    for (const QChar ch : value) {
        if (ch == '\\') { ++slashes; continue; }
        result += QString(slashes * (ch == '"' ? 2 : 1), '\\');
        if (ch == '"') result += '\\';
        result += ch;
        slashes = 0;
    }
    return result + QString(slashes * 2, '\\') + '"';
}

bool alive(HANDLE process) { return process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT; }
void diagnostic(const QByteArray& message) { fwrite(message.constData(), 1, message.size(), stderr); fflush(stderr); }

bool elevated()
{
    HANDLE raw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw)) return false;
    const Handle token(raw);
    TOKEN_ELEVATION value{};
    DWORD size = 0;
    return GetTokenInformation(token.get(), TokenElevation, &value, sizeof(value), &size) && value.TokenIsElevated;
}

std::wstring pipeName(const QString& session)
{
    return (QStringLiteral("\\\\.\\pipe\\FrameLabCapture-") + session).toStdWString();
}

HANDLE createPipe(const std::wstring& name)
{
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;OW)", SDDL_REVISION_1, &descriptor, nullptr))
        return INVALID_HANDLE_VALUE;
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
    const auto pipe = CreateNamedPipeW(name.c_str(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1, BufferSize, 256 * 1024, 0, &attributes);
    LocalFree(descriptor);
    return pipe;
}

HANDLE openPipe(const std::wstring& name)
{
    // 服务端来自普通权限进程。它只应能识别对端，不能借管道模拟对端的管理员身份。
    return CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
}

bool peerIs(HANDLE pipe, DWORD expected, BOOL (WINAPI* query)(HANDLE, PULONG))
{
    ULONG pid = 0;
    return expected && query(pipe, &pid) && pid == expected;
}

bool connectPeer(HANDLE pipe, DWORD pid)
{
    if (!ConnectNamedPipe(pipe, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED) return false;
    if (peerIs(pipe, pid, GetNamedPipeClientProcessId)) return true;
    DisconnectNamedPipe(pipe);
    return false;
}

bool writeMessage(HANDLE pipe, HANDLE completion, const QByteArray& message)
{
    OVERLAPPED operation{};
    operation.hEvent = completion;
    ResetEvent(completion);
    DWORD written = 0;
    if (WriteFile(pipe, message.constData(), DWORD(message.size()), &written, &operation))
        return written == DWORD(message.size());
    if (GetLastError() != ERROR_IO_PENDING) return false;
    if (WaitForSingleObject(completion, 1500) == WAIT_OBJECT_0
        && GetOverlappedResult(pipe, &operation, &written, FALSE))
        return written == DWORD(message.size());
    CancelIoEx(pipe, &operation);
    GetOverlappedResult(pipe, &operation, &written, TRUE);
    return false;
}

bool writeChannel(HANDLE pipe, HANDLE completion, char channel, const QByteArray& bytes)
{
    for (qsizetype offset = 0; offset < bytes.size(); offset += BufferSize - 1) {
        QByteArray message(1, channel);
        message.append(bytes.constData() + offset, qMin(qsizetype(BufferSize - 1), bytes.size() - offset));
        if (!writeMessage(pipe, completion, message)) return false;
    }
    return true;
}

class TextOutput {
public:
    explicit TextOutput(FILE* destination) : output(destination) {}
    void write(QByteArray bytes)
    {
        if (!initialized) {
            prefix.append(bytes);
            if (prefix.size() < 2) return;
            bytes.swap(prefix);
            prefix.clear();
            if (bytes.startsWith("\xff\xfe")) {
                decoder = QStringDecoder(QStringDecoder::Utf16LE);
                bytes.remove(0, 2);
            } else if (bytes.startsWith("\xfe\xff")) {
                decoder = QStringDecoder(QStringDecoder::Utf16BE);
                bytes.remove(0, 2);
            }
            initialized = true;
        }
        const QByteArray utf8 = encoder(decoder(bytes));
        if (!utf8.isEmpty()) { fwrite(utf8.constData(), 1, utf8.size(), output); fflush(output); }
    }
    void flush()
    {
        if (!prefix.isEmpty()) { fwrite(prefix.constData(), 1, prefix.size(), output); fflush(output); }
    }
private:
    FILE* output;
    QStringDecoder decoder{QStringDecoder::Utf8};
    QStringEncoder encoder{QStringEncoder::Utf8};
    QByteArray prefix;
    bool initialized = false;
};

void terminateCapture(QProcess& capture, const QString& executable, const QString& session)
{
    if (capture.state() == QProcess::NotRunning) return;
    // 仅停止本次随机命名的 ETW 会话，随后有界等待 PresentMon 排空。
    QProcess stop;
    stop.setStandardOutputFile(QProcess::nullDevice());
    stop.setStandardErrorFile(QProcess::nullDevice());
    stop.start(executable, {"--session_name", session, "--terminate_existing_session"});
    if (!stop.waitForFinished(2000)) { stop.kill(); stop.waitForFinished(500); }
    if (!capture.waitForFinished(2000)) { capture.kill(); capture.waitForFinished(500); }
}

int collect(DWORD ownerPid, quint32 pid, const QString& session)
{
    if (!elevated()) return 5;
    const Handle owner(OpenProcess(SYNCHRONIZE, FALSE, ownerPid));
    if (!alive(owner.get())) return 6;
    const Handle pipe(openPipe(pipeName(session)));
    const Handle completion(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!pipe.valid() || !completion.valid() || !peerIs(pipe.get(), ownerPid, GetNamedPipeServerProcessId))
        return 6;
    const QString executable = QCoreApplication::applicationDirPath() + "/capture/PresentMon-2.5.1-x64.exe";
    if (!QFileInfo::exists(executable)) return 7;
    QProcess capture;
    capture.start(executable, {"--process_id", QString::number(pid), "--output_stdout",
        "--no_console_stats", "--track_frame_type", "--track_pc_latency", "--write_display_time", "--terminate_on_proc_exit", "--session_name", session});
    if (!capture.waitForStarted(5000)) return 8;
    QElapsedTimer lifetime;
    lifetime.start();
    qint64 totalFrames = 0;
    bool connected = writeMessage(pipe.get(), completion.get(), "R");
    const auto drain = [&] {
        const auto frames = capture.readAllStandardOutput();
        const auto errors = capture.readAllStandardError();
        totalFrames += frames.size();
        return totalFrames <= CaptureLimit
            && writeChannel(pipe.get(), completion.get(), 'F', frames)
            && writeChannel(pipe.get(), completion.get(), 'E', errors);
    };
    while (connected && capture.state() != QProcess::NotRunning) {
        capture.waitForFinished(25);
        DWORD available = 0;
        connected = drain();
        if (!PeekNamedPipe(pipe.get(), nullptr, 0, nullptr, &available, nullptr)) connected = false;
        if (!connected || available || !alive(owner.get()) || lifetime.elapsed() > 8 * 60 * 60 * 1000)
            break;
    }
    terminateCapture(capture, executable, session);
    if (connected) drain();
    return capture.exitStatus() == QProcess::NormalExit ? capture.exitCode() : 9;
}

bool drainMessages(HANDLE pipe, TextOutput& frames, TextOutput& errors)
{
    char buffer[BufferSize];
    bool received = false;
    for (int i = 0; i < 64; ++i) {
        DWORD read = 0;
        if (!ReadFile(pipe, buffer, sizeof(buffer), &read, nullptr) || !read) break;
        received = true;
        if (buffer[0] == 'R' && read == 1) diagnostic("FRAME_LAB_CAPTURE_READY\n");
        if (buffer[0] == 'F') frames.write(QByteArray(buffer + 1, read - 1));
        if (buffer[0] == 'E') errors.write(QByteArray(buffer + 1, read - 1));
    }
    return received;
}

int selfTest()
{
    const QString text = QStringLiteral("Application,MsBetweenPresents\n游戏🎮,16.7\napp,25");
    for (const auto encoding : {QStringConverter::Utf8, QStringConverter::Utf16LE, QStringConverter::Utf16BE}) {
        QStringEncoder encoder(encoding);
        QByteArray bytes = encoder(text);
        if (encoding == QStringConverter::Utf16LE) bytes.prepend("\xff\xfe");
        else if (encoding == QStringConverter::Utf16BE) bytes.prepend("\xfe\xff");
        for (const auto alternate : {false, true}) {
            FILE* raw = nullptr;
            if (tmpfile_s(&raw) || !raw) return 1;
            TextOutput output(raw);
            for (qsizetype offset = 0; offset < bytes.size(); offset += alternate ? 1 : bytes.size())
                output.write(bytes.mid(offset, alternate ? 1 : bytes.size()));
            output.flush();
            rewind(raw);
            QByteArray actual(text.toUtf8().size() + 16, '\0');
            actual.resize(qsizetype(fread(actual.data(), 1, actual.size(), raw)));
            fclose(raw);
            if (actual != text.toUtf8()) {
                diagnostic("Capture text decoding check failed for encoding " + QByteArray::number(int(encoding)) + "\n");
                return 1;
            }
        }
    }

    const auto name = pipeName("QtBenchmark-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
    const Handle server(createPipe(name));
    if (!server.valid()) { diagnostic("Create pipe: " + QByteArray::number(GetLastError()) + "\n"); return 1; }
    const Handle client(openPipe(name));
    if (!client.valid()) { diagnostic("Open pipe: " + QByteArray::number(GetLastError()) + "\n"); return 1; }
    const Handle completion(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    const auto self = GetCurrentProcessId();
    if (!completion.valid() || !peerIs(client.get(), self, GetNamedPipeServerProcessId)
        || !connectPeer(server.get(), self) || !writeMessage(client.get(), completion.get(), "Ftest")) {
        diagnostic("Connect and write: " + QByteArray::number(GetLastError()) + "\n");
        return 1;
    }
    char bytes[5]{};
    DWORD size = 0;
    if (!ReadFile(server.get(), bytes, sizeof(bytes), &size, nullptr) || QByteArray(bytes, size) != "Ftest")
        return 1;
    if (!WriteFile(server.get(), "S", 1, &size, nullptr) || size != 1
        || !PeekNamedPipe(client.get(), nullptr, 0, nullptr, &size, nullptr) || size != 1) return 1;
    return 0;
}
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
    const QStringList args = app.arguments();
    if (args.size() == 2 && args[1] == "--self-test") return selfTest();
    const bool child = args.size() == 8 && args[1] == "--elevated" && args[2] == "--owner";
    const int base = child ? 4 : 1;
    if ((!child && args.size() != 5)
        || args.value(base) != "--process-id" || args.value(base + 2) != "--session") return 2;
    bool ok = false;
    const quint32 pid = args.value(base + 1).toUInt(&ok);
    const QString session = args.value(base + 3);
    if (!ok || !pid || !QRegularExpression(
            "^QtBenchmark-[0-9a-fA-F]{8}(?:-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}$").match(session).hasMatch()) return 2;
    if (child) {
        const DWORD owner = args[3].toUInt(&ok);
        return ok && owner ? collect(owner, pid, session) : 2;
    }

    const Handle pipe(createPipe(pipeName(session)));
    if (!pipe.valid()) return 3;
    const QStringList childArgs{"--elevated", "--owner", QString::number(GetCurrentProcessId()),
        "--process-id", QString::number(pid), "--session", session};
    QStringList quoted;
    for (const auto& argument : childArgs) quoted << quote(argument);
    const std::wstring executable = QDir::toNativeSeparators(app.applicationFilePath()).toStdWString();
    const std::wstring parameters = quoted.join(' ').toStdWString();
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SHELLEXECUTEINFOW launch{};
    launch.cbSize = sizeof(launch);
    launch.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    launch.lpVerb = L"runas";
    launch.lpFile = executable.c_str();
    launch.lpParameters = parameters.c_str();
    launch.nShow = SW_HIDE;
    const bool launched = ShellExecuteExW(&launch);
    const DWORD launchError = launched ? 0 : GetLastError();
    if (SUCCEEDED(com)) CoUninitialize();
    const Handle childProcess(launch.hProcess);
    if (!launched || !childProcess.valid()) {
        diagnostic(launchError == ERROR_CANCELLED ? QByteArray("Windows capture authorization cancelled.\n")
            : "Windows capture authorization failed: " + QByteArray::number(launchError) + "\n");
        return launchError == ERROR_CANCELLED ? 10 : 11;
    }

    const DWORD childPid = GetProcessId(childProcess.get());
    TextOutput frames(stdout), errors(stderr);
    bool connected = false;
    bool stopping = false;
    while (alive(childProcess.get())) {
        if (!connected) connected = connectPeer(pipe.get(), childPid);
        DWORD available = 0, sent = 0;
        if (connected && !stopping && (!PeekNamedPipe(GetStdHandle(STD_INPUT_HANDLE), nullptr, 0, nullptr, &available, nullptr)
                || available))
            stopping = WriteFile(pipe.get(), "S", 1, &sent, nullptr) && sent == 1;
        if (!connected || !drainMessages(pipe.get(), frames, errors)) QThread::msleep(15);
    }
    if (!connected) connected = connectPeer(pipe.get(), childPid);
    if (connected) while (drainMessages(pipe.get(), frames, errors)) {}
    frames.flush();
    errors.flush();
    DWORD code = 12;
    GetExitCodeProcess(childProcess.get(), &code);
    if (code && !stopping) diagnostic("Elevated capture exited: " + QByteArray::number(code) + "\n");
    return static_cast<int>(code);
}
