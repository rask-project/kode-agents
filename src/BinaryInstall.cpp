#include "BinaryInstall.h"

#include <Kode/Sdk/Process.h>

#include <QStandardPaths>
#include <QSysInfo>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

bool remote(const QUrl &folder)
{
    return folder.scheme() == u"ssh"_s;
}

} // namespace

BinaryInstall::BinaryInstall(Agent agent, const QUrl &folder, Done done, QObject *parent)
    : QObject{parent}
    , m_agent{std::move(agent)}
    , m_folder{folder}
    , m_done{std::move(done)}
    , m_process{std::make_unique<sdk::Process>()}
{
    m_process->setFolder(folder);
    if (!remote(folder)) {
        m_process->setProgram(u"/bin/sh"_s);
        install(platformOf(u"Darwin "_s + QSysInfo::currentCpuArchitecture()), false);
        return;
    }
    m_process->setProgram(u"sh"_s);
    m_process->setArguments({u"-c"_s, u"uname -sm; ldd --version 2>&1 | head -n 1"_s});
    connect(m_process.get(), &sdk::Process::finished, this, &BinaryInstall::probed);
    m_process->start();
}

BinaryInstall::~BinaryInstall() = default;

QString BinaryInstall::script()
{
    return uR"sh(set -e
base=$1 id=$2 version=$3 url=$4 sum=$5 cmd=${6#./}
case $base in "~/"*) base=$HOME/${base#"~/"} ;; esac
dir=$base/$id/$version
if [ ! -x "$dir/$cmd" ]; then
    part=$dir.part.$$
    trap 'rm -rf "$part"' EXIT
    rm -rf "$part"
    mkdir -p "$part"
    cd "$part"
    if command -v curl >/dev/null 2>&1; then
        curl -fsSL -o download "$url" || { echo "Could not download $url" >&2; exit 1; }
    else
        wget -q -O download "$url" || { echo "Could not download $url" >&2; exit 1; }
    fi
    if [ -n "$sum" ]; then
        got=$(sha256sum download 2>/dev/null || shasum -a 256 download)
        if [ "${got%% *}" != "$sum" ]; then
            echo "The download's checksum is not the registry's." >&2
            exit 1
        fi
    fi
    case ${url%%\?*} in
    *.zip)
        unzip -q download 2>/dev/null || bsdtar -xf download 2>/dev/null || python3 -m zipfile -e download . ||
            { echo "Could not extract it: install unzip." >&2; exit 1; } ;;
    *.tar.gz | *.tgz | *.tar.bz2 | *.tbz2 | *.tar.xz | *.txz | *.tar) tar -xf download ;;
    *) mkdir -p "$(dirname "$cmd")" && mv download "$cmd" ;;
    esac
    rm -f download
    chmod +x "$cmd"
    cd "$base/$id"
    rm -rf "$dir"
    mv "$part" "$dir"
    for old in "$base/$id"/*; do
        [ "$old" = "$dir" ] || rm -rf "$old"
    done
fi
printf '%s\n' "$dir/$cmd"
)sh"_s;
}

void BinaryInstall::probed()
{
    const QStringList lines{QString::fromUtf8(m_process->readAll()).split(u'\n')};
    if (m_process->exitCode() != 0 || lines.isEmpty()) {
        finish(std::unexpected{failure()});
        return;
    }
    disconnect(m_process.get(), nullptr, this, nullptr);
    install(platformOf(lines.first()), lines.size() > 1 && lines.at(1).contains(u"musl"_s, Qt::CaseInsensitive));
}

void BinaryInstall::install(const QString &platform, bool musl)
{
    const std::optional<Binary> binary{binaryFor(m_agent, platform, musl)};
    if (binary) {
        m_binary = *binary;
    } else {
        finish(std::unexpected{
            tr("%1 has no build for %2.").arg(m_agent.name, platform.isEmpty() ? tr("this system") : platform)
        });
        return;
    }
    const QString cache{
        remote(m_folder)
            ? u"~/.cache/kode/agents"_s
            : QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/plugins/agents/binaries"_s
    };
    m_process->setArguments(
        {u"-c"_s,
         script(),
         u"kode-install"_s,
         cache,
         m_agent.id,
         m_agent.version.isEmpty() ? u"current"_s : m_agent.version,
         binary->archive,
         binary->sha256,
         binary->cmd}
    );
    connect(m_process.get(), &sdk::Process::finished, this, &BinaryInstall::installed);
    m_process->start();
}

void BinaryInstall::installed()
{
    const QString path{QString::fromUtf8(m_process->readAll()).trimmed().section(u'\n', -1)};
    if (m_process->exitCode() != 0 || path.isEmpty()) {
        finish(std::unexpected{failure()});
        return;
    }
    finish(Installed{.program = path, .arguments = m_binary.arguments, .environment = m_binary.environment});
}

QString BinaryInstall::failure() const
{
    const QString errors{m_process->errorText().trimmed()};
    const QString why{errors.isEmpty() ? m_process->error() : errors.section(u'\n', -3)};
    return tr("%1 could not be installed: %2").arg(m_agent.name, why.isEmpty() ? tr("the installation failed") : why);
}

void BinaryInstall::finish(std::expected<Installed, QString> result)
{
    // Queued: the caller may drop this install from its callback.
    QMetaObject::invokeMethod(
        this,
        [done = std::move(m_done), result = std::move(result)] { done(result); },
        Qt::QueuedConnection
    );
}

} // namespace kode::plugins::agents
