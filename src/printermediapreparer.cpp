#include "printermediapreparer.h"

#include "mediatransform.h"
#include "printermediafileintegrity.h"
#include "printermediaidentity.h"
#include "printerprotocol.h"
#include "privatedirectorypath.h"
#include "turrismediaformat.h"

#include <panorama/media.hpp>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QProcess>
#include <QStandardPaths>

#include <optional>
#include <utility>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

namespace {

constexpr int kMediaPreparationDeadlineMs = 15 * 60 * 1000;
constexpr int kThumbnailPreparationDeadlineMs = 2 * 60 * 1000;
const qint64 kMediaPreparationOutputCapBytes =
    tryx::printer_media_file_integrity::kMaximumPreparedMediaBytes +
    1024LL * 1024LL;

struct SourceVideoInfo {
    qint64 kbps = 0;
    double framesPerSecond = 0.0;
    int width = 0;
    int height = 0;
};

double parseFrameRate(const QString &value) {
    const QStringList parts = value.split(QLatin1Char('/'));
    bool numeratorOk = false;
    const double numerator = parts.value(0).toDouble(&numeratorOk);
    if (!numeratorOk || numerator <= 0.0) {
        return 0.0;
    }
    if (parts.size() < 2) {
        return numerator;
    }
    bool denominatorOk = false;
    const double denominator = parts.at(1).toDouble(&denominatorOk);
    return denominatorOk && denominator > 0.0 ? numerator / denominator : 0.0;
}

// Reads the source parameters the official converter derives its video
// bitrate from. Runs on the preparation thread; a missing or slow ffprobe
// only falls back to the converter's default bitrate.
SourceVideoInfo probeSourceVideo(const QString &ffprobe, const QString &path) {
    SourceVideoInfo info;
    if (ffprobe.isEmpty()) {
        return info;
    }
    QProcess process;
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start(ffprobe,
                  {QStringLiteral("-v"), QStringLiteral("error"),
                   QStringLiteral("-select_streams"), QStringLiteral("v:0"),
                   QStringLiteral("-show_entries"),
                   QStringLiteral("stream=width,height,avg_frame_rate,r_frame_rate,"
                                  "bit_rate:format=bit_rate"),
                   QStringLiteral("-of"), QStringLiteral("json"), path});
    if (!process.waitForFinished(15000) ||
        process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        process.kill();
        process.waitForFinished(1000);
        return info;
    }
    const QJsonObject root =
        QJsonDocument::fromJson(process.readAllStandardOutput()).object();
    const QJsonObject stream =
        root.value(QStringLiteral("streams")).toArray().at(0).toObject();
    const auto bitRate = [](const QJsonObject &object) {
        return object.value(QStringLiteral("bit_rate")).toString().toLongLong();
    };
    qint64 bitsPerSecond = bitRate(stream);
    if (bitsPerSecond <= 0) {
        bitsPerSecond = bitRate(root.value(QStringLiteral("format")).toObject());
    }
    info.kbps = bitsPerSecond > 0 ? bitsPerSecond / 1000 : 0;
    info.framesPerSecond =
        parseFrameRate(stream.value(QStringLiteral("avg_frame_rate")).toString());
    if (info.framesPerSecond <= 0.0) {
        info.framesPerSecond =
            parseFrameRate(stream.value(QStringLiteral("r_frame_rate")).toString());
    }
    info.width = stream.value(QStringLiteral("width")).toInt();
    info.height = stream.value(QStringLiteral("height")).toInt();
    return info;
}

// Which words describe media prepared with the official media header:
// every Turris kind, a PASE-family still, or a HOLO or STAGE video, GIF or
// still.
enum class OfficialMediaWording { Turris, Still, Media };

OfficialMediaWording officialMediaWording(quint16 productId, quint32 kind) {
    const std::optional<PrinterProductProfile> profile =
        printerProductProfileForId(productId);
    if (profile && profile->family == PrinterProtocolFamily::Turris) {
        return OfficialMediaWording::Turris;
    }
    return tryx::turris_media::isStillImageKind(kind)
        ? OfficialMediaWording::Still
        : OfficialMediaWording::Media;
}

QString ffprobeRequiredMessage(OfficialMediaWording wording) {
    switch (wording) {
    case OfficialMediaWording::Turris:
        return PrinterMediaPreparer::tr(
            "ffprobe is required to prepare Turris media");
    case OfficialMediaWording::Still:
        return PrinterMediaPreparer::tr(
            "ffprobe is required to prepare still images");
    case OfficialMediaWording::Media:
        break;
    }
    return PrinterMediaPreparer::tr(
        "ffprobe is required to prepare this media");
}

QString preparationTimedOutMessage(OfficialMediaWording wording) {
    switch (wording) {
    case OfficialMediaWording::Turris:
        return PrinterMediaPreparer::tr(
            "Turris media preparation timed out");
    case OfficialMediaWording::Still:
        return PrinterMediaPreparer::tr(
            "Still image preparation timed out");
    case OfficialMediaWording::Media:
        break;
    }
    return PrinterMediaPreparer::tr("Media preparation timed out");
}

QString printerTempPath(const QString &fileName) {
    const QString directory =
        QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
            .filePath(QStringLiteral("prepared-media"));
    tryx::makePrivateDirectoryPath(directory);
    return QDir(directory).filePath(fileName);
}

}  // namespace

using tryx::printer_media_file_integrity::SafeSourceHashResult;
using tryx::printer_media_file_integrity::hashPrivateRegularFile;
using tryx::printer_media_file_integrity::hashRegularSourceFile;
using tryx::printer_media_file_integrity::isSha256Hex;
using tryx::printer_media_file_integrity::sha256File;
using tryx::printer_media_identity::generatedPrinterMediaName;
using tryx::printer_media_identity::h264PrinterName;
using tryx::printer_media_identity::printerConversionProfile;
using tryx::printer_media_identity::printerMediaConversionIdentity;
using tryx::printer_media_identity::printerMediaSizeForConversionIdentity;
using tryx::printer_media_identity::printerMediaUsesMediaHeader;

namespace turris_media = tryx::turris_media;

PrinterMediaPreparer::PrinterMediaPreparer(QObject *parent)
    : QObject(parent),
      process_(new QProcess(this)),
      processDeadlineTimer_(new QTimer(this)) {
#ifdef Q_OS_UNIX
    // FFmpeg creates new media and thumbnails, so source permissions do not
    // carry over. Keep them private from creation without changing the
    // runtime's process-wide mask or weakening the retry-cache checks.
    process_->setChildProcessModifier([]() {
        ::umask(S_IRWXG | S_IRWXO);
    });
#endif
    processDeadlineTimer_->setSingleShot(true);
    connect(processDeadlineTimer_, &QTimer::timeout, this, [this]() {
        if (!active_ || process_->state() == QProcess::NotRunning) {
            return;
        }
        preparationTimedOut_ = true;
        process_->kill();
    });
    process_->setProcessChannelMode(QProcess::MergedChannels);
    connect(process_, &QProcess::readyRead, this, [this]() {
        processOutput_.append(process_->readAll());
        constexpr qsizetype kMaxDiagnosticBytes = 8192;
        if (processOutput_.size() > kMaxDiagnosticBytes) {
            processOutput_ = processOutput_.right(kMaxDiagnosticBytes);
        }
    });
    connect(process_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus status) {
                finishPreparation(exitCode, status == QProcess::NormalExit);
            });
    connect(process_, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) {
                if (active_ && error == QProcess::FailedToStart) {
                    finishPreparation(-1, false);
                }
            });
}

PrinterMediaPreparer::~PrinterMediaPreparer() {
    shutdown();
}

void PrinterMediaPreparer::analyzeSource(
    const QString &operationId, const QString &localPath,
    quint64 generation,
    const TryxRuntimeMediaTransform &transform,
    quint16 productId) {
    analyzeSourceWithPreparationProfile(
        operationId, localPath, generation,
        tryxFullFrameMediaPreparationProfile(transform),
        productId);
}

void PrinterMediaPreparer::analyzeSourceWithPreparationProfile(
    const QString &operationId, const QString &localPath,
    quint64 generation,
    const TryxRuntimeMediaPreparationProfileV1 &profile,
    quint16 productId) {
    const auto isCancelled = [this, operationId, generation]() {
        const quint64 gate = preparationGenerationGate_.load(
            std::memory_order_acquire);
        if (gate != 0 && gate != generation) {
            return true;
        }
        QMutexLocker locker(&preparationCancellationMutex_);
        return cancelledPreparationOperations_.contains(operationId);
    };
    const QString conversionProfile = printerConversionProfile(
        localPath, profile, productId);
    if (conversionProfile.isEmpty()) {
        emit failed(operationId,
                    tryxMediaPreparationProfileV1IsValid(profile)
                        ? tr("Unsupported media file type")
                        : tr("Media preparation profile is invalid"),
                    generation);
        return;
    }
    const SafeSourceHashResult result =
        hashRegularSourceFile(localPath, isCancelled);
    if (result.cancelled) {
        return;
    }
    if (!isSha256Hex(result.sha256) || result.size <= 0) {
        emit failed(
            operationId,
            result.error.isEmpty()
                ? tr("Could not calculate the source media content hash")
                : result.error,
            generation);
        return;
    }
    emit sourceAnalyzed(operationId, localPath, result.sha256,
                        result.size, conversionProfile, generation);
}

void PrinterMediaPreparer::cancelRetryValidation(
    const QString &validationId) {
    if (validationId.isEmpty()) {
        return;
    }
    QMutexLocker locker(&retryValidationMutex_);
    cancelledRetryValidations_.insert(validationId);
}

void PrinterMediaPreparer::clearRetryValidationCancellation(
    const QString &validationId) {
    QMutexLocker locker(&retryValidationMutex_);
    cancelledRetryValidations_.remove(validationId);
}

void PrinterMediaPreparer::requestOperationCancellation(
    const QString &operationId) {
    if (operationId.isEmpty()) {
        return;
    }
    QMutexLocker startLocker(&preparationStartMutex_);
    QMutexLocker locker(&preparationCancellationMutex_);
    cancelledPreparationOperations_.insert(operationId);
}

void PrinterMediaPreparer::requestGenerationCancellation(
    quint64 currentGeneration) {
    QMutexLocker startLocker(&preparationStartMutex_);
    quint64 observed = preparationGenerationGate_.load(
        std::memory_order_acquire);
    while (observed < currentGeneration &&
           !preparationGenerationGate_.compare_exchange_weak(
               observed, currentGeneration, std::memory_order_release,
               std::memory_order_acquire)) {
    }
}

void PrinterMediaPreparer::prepare(const QString &operationId,
                                   const QString &devicePath,
                                   const QString &localPath,
                                   const QString &expectedSourceSha256,
                                   quint64 generation,
                                   const TryxRuntimeMediaTransform &transform,
                                   quint16 productId) {
    prepareWithPreparationProfile(
        operationId, devicePath, localPath,
        expectedSourceSha256, generation,
        tryxFullFrameMediaPreparationProfile(transform),
        productId);
}

void PrinterMediaPreparer::prepareWithPreparationProfile(
    const QString &operationId, const QString &devicePath,
    const QString &localPath,
    const QString &expectedSourceSha256, quint64 generation,
    const TryxRuntimeMediaPreparationProfileV1 &profile,
    quint16 productId) {
    if (shuttingDown_) {
        return;
    }
    if (active_) {
        pendingOperationId_ = operationId;
        pendingDevicePath_ = devicePath;
        pendingLocalPath_ = localPath;
        pendingExpectedSourceSha256_ = expectedSourceSha256;
        pendingTransform_ = profile.transform;
        pendingPreparationProfile_ = profile;
        pendingRecoveredVideo_ = false;
        pendingProductId_ = productId;
        pendingGeneration_ = generation;
        hasPending_ = true;
        cancelling_ = true;
        process_->kill();
        return;
    }
    startPreparation(operationId, devicePath, localPath,
                     expectedSourceSha256, generation, profile, false,
                     productId);
}

void PrinterMediaPreparer::prepareRecovered(
    const QString &operationId, const QString &devicePath,
    const QString &localPath, const QString &expectedSourceSha256,
    quint64 generation, const TryxRuntimeMediaTransform &transform,
    quint16 productId) {
    prepareRecoveredWithPreparationProfile(
        operationId, devicePath, localPath,
        expectedSourceSha256, generation,
        tryxFullFrameMediaPreparationProfile(transform),
        productId);
}

void PrinterMediaPreparer::prepareRecoveredWithPreparationProfile(
    const QString &operationId, const QString &devicePath,
    const QString &localPath,
    const QString &expectedSourceSha256, quint64 generation,
    const TryxRuntimeMediaPreparationProfileV1 &profile,
    quint16 productId) {
    if (shuttingDown_) {
        return;
    }
    if (active_) {
        pendingOperationId_ = operationId;
        pendingDevicePath_ = devicePath;
        pendingLocalPath_ = localPath;
        pendingExpectedSourceSha256_ = expectedSourceSha256;
        pendingTransform_ = profile.transform;
        pendingPreparationProfile_ = profile;
        pendingRecoveredVideo_ = true;
        pendingProductId_ = productId;
        pendingGeneration_ = generation;
        hasPending_ = true;
        cancelling_ = true;
        process_->kill();
        return;
    }
    startPreparation(operationId, devicePath, localPath,
                     expectedSourceSha256, generation, profile, true,
                     productId);
}

void PrinterMediaPreparer::startPreparation(
    const QString &operationId, const QString &devicePath,
    const QString &localPath,
    const QString &expectedSourceSha256, quint64 generation,
    const TryxRuntimeMediaTransform &transform,
    bool recoveredVideo, quint16 productId) {
    startPreparation(
        operationId, devicePath, localPath,
        expectedSourceSha256, generation,
        tryxFullFrameMediaPreparationProfile(transform),
        recoveredVideo, productId);
}

void PrinterMediaPreparer::startPreparation(const QString &operationId,
                                            const QString &devicePath,
                                            const QString &localPath,
                                            const QString &expectedSourceSha256,
                                            quint64 generation,
                                            const TryxRuntimeMediaPreparationProfileV1 &profile,
                                            bool recoveredVideo,
                                            quint16 productId) {
    const auto isCancelled = [this, operationId, generation]() {
        const quint64 gate = preparationGenerationGate_.load(
            std::memory_order_acquire);
        if (gate != 0 && gate != generation) {
            return true;
        }
        QMutexLocker locker(&preparationCancellationMutex_);
        return cancelledPreparationOperations_.contains(operationId);
    };
    if (isCancelled()) {
        {
            QMutexLocker locker(&preparationCancellationMutex_);
            cancelledPreparationOperations_.remove(operationId);
        }
        emit failed(operationId,
                    tr("Media preparation was cancelled before it started"),
                    generation);
        return;
    }
    const std::optional<PrinterProductProfile> productProfile =
        printerProductProfileForId(productId);
    if (!productProfile || !productProfile->mediaUploadSupported) {
        emit failed(
            operationId,
            tr("Media upload is not supported for USB product %1")
                .arg(printerProductIdString(productId)),
            generation);
        return;
    }
    const QFileInfo inputInfo(localPath);
    if (!inputInfo.exists() || !inputInfo.isFile()) {
        emit failed(operationId, tr("Media file does not exist"), generation);
        return;
    }
    if (!expectedSourceSha256.isEmpty() &&
        !isSha256Hex(expectedSourceSha256)) {
        emit failed(operationId,
                    tr("Source media content identity is invalid"),
                    generation);
        return;
    }
    QString transformError;
    if (!tryxMediaPreparationProfileV1IsValid(
            profile, &transformError)) {
        emit failed(operationId,
                    tr("Media preparation profile is invalid: %1")
                        .arg(transformError),
                    generation);
        return;
    }
    const QString mediaConversion =
        printerMediaConversionIdentity(*productProfile, profile);
    const QSize targetSize = printerMediaSizeForConversionIdentity(
        mediaConversion, *productProfile);
    if (!targetSize.isValid()) {
        emit failed(
            operationId,
            tr("The selected media preparation target is not supported for USB product %1")
                .arg(printerProductIdString(productId)),
            generation);
        return;
    }

    // A copy pulled from the device is raw H.264 or, for a still in the
    // official format, the media header followed by raw H.264. A still stays
    // a still: one frame with the header, named and identified like an
    // uploaded picture. A headerless copy, including a minute-long still
    // from earlier versions, is prepared as video.
    const turris_media::MediaHeaderPrefix recoveredHeader = recoveredVideo
        ? turris_media::readMediaHeaderPrefix(localPath)
        : turris_media::MediaHeaderPrefix{};
    const auto type = recoveredVideo
        ? (turris_media::isStillImageMediaHeader(recoveredHeader)
               ? panorama::MediaType::Image
               : panorama::MediaType::Video)
        : panorama::Media::detect_type(localPath.toStdString());
    QString baseExtension;
    switch (type) {
    case panorama::MediaType::Image:
        baseExtension = QStringLiteral("png");
        break;
    case panorama::MediaType::Video:
        baseExtension = QStringLiteral("mp4");
        break;
    case panorama::MediaType::Gif:
        baseExtension = QStringLiteral("gif");
        break;
    case panorama::MediaType::Unknown:
        emit failed(operationId, tr("Unsupported media file type"), generation);
        return;
    }

    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty()) {
        emit failed(operationId,
                    tr("ffmpeg not found. Install it with your system package manager"),
                    generation);
        return;
    }
    const bool stillImage = type == panorama::MediaType::Image;
    // Media with the official header is encoded with the official
    // converter's settings: every kind for products with the MxhdH264
    // container (Turris, HOLO, STAGE) and PASE-family stills.
    const bool mediaHeader =
        printerMediaUsesMediaHeader(productId, stillImage);
    if (mediaHeader &&
        QStandardPaths::findExecutable(QStringLiteral("ffprobe")).isEmpty()) {
        emit failed(operationId,
                    ffprobeRequiredMessage(officialMediaWording(
                        productId,
                        stillImage ? turris_media::kImageKind
                                   : turris_media::kVideoKind)),
                    generation);
        return;
    }

    const QString remoteBaseName =
        generatedPrinterMediaName(baseExtension, productId);
    const QString remoteName = h264PrinterName(
        remoteBaseName, productId, profile);
    const QString outputPath = printerTempPath(remoteName);
    const QString rawMediaPath = mediaHeader
        ? outputPath + QStringLiteral(".raw.h264")
        : QString();
    const QString mediaOutputPath = mediaHeader
        ? rawMediaPath
        : outputPath;
    const QString stagedThumbnailPath = outputPath + QStringLiteral(".jpg");
    const QString stagedThumbnailTempPath =
        outputPath + QStringLiteral(".part.jpg");
    QFile::remove(outputPath);
    if (!rawMediaPath.isEmpty()) {
        QFile::remove(rawMediaPath);
    }
    QFile::remove(stagedThumbnailPath);
    QFile::remove(stagedThumbnailTempPath);

    QStringList arguments{QStringLiteral("-y")};
    if (recoveredVideo) {
        // The decoder reads only the raw stream after a media header.
        if (recoveredHeader.size > 0) {
            arguments << QStringLiteral("-skip_initial_bytes")
                      << QString::number(recoveredHeader.size);
        }
        arguments << QStringLiteral("-f") << QStringLiteral("h264")
                  << QStringLiteral("-framerate") << QStringLiteral("30");
    }
    const QString filter = tryxMediaTransformFfmpegFilter(
        profile.transform,
        targetSize.width(), targetSize.height());
    if (filter.isEmpty()) {
        emit failed(operationId, tr("Media transform filter is invalid"),
                    generation);
        return;
    }
    arguments << QStringLiteral("-i") << localPath
              << QStringLiteral("-c:v") << QStringLiteral("libx264");
    if (mediaHeader) {
        // Mirrors the official converter, which uses the same settings for
        // every product: libx264 "fast", main 4.1, one-second GOP without
        // B-frames, full-range BT.709, the same x264 parameter set, 60 fps
        // for video and GIF and 30 fps for a single-frame still; media for
        // one split area is 30 fps for every kind. Video uses the
        // converter's source-derived bitrate; a still uses CRF 18; GIF
        // uses CRF 18 with the animation tune and without scene cuts. The
        // sample aspect ratio is left unset, so the SPS carries no
        // aspect-ratio VUI, like the official output. Products with the
        // MxhdH264 container take every kind through here, the PASE family
        // only stills.
        const bool officialImage = stillImage;
        const bool officialGif = type == panorama::MediaType::Gif;
        const quint32 officialKind = officialImage
            ? turris_media::kImageKind
            : type == panorama::MediaType::Gif ? turris_media::kGifKind
                                               : turris_media::kVideoKind;
        const quint32 officialFramesPerSecond =
            turris_media::framesPerSecondForKind(
                officialKind,
                profile.target == QStringLiteral("SplitArea"));
        const QString framesPerSecond =
            QString::number(officialFramesPerSecond);
        const QString defaultRate = QStringLiteral("fps=30");
        if (!filter.endsWith(defaultRate)) {
            emit failed(operationId, tr("Media transform filter is invalid"),
                        generation);
            return;
        }
        const QString officialFilter =
            filter.left(filter.size() - defaultRate.size()) +
            QStringLiteral("fps=") + framesPerSecond +
            QStringLiteral(",scale=in_range=auto:out_range=full:out_color_matrix=bt709"
                           ",setsar=0");
        arguments << QStringLiteral("-preset") << QStringLiteral("fast");
        if (officialGif) {
            arguments << QStringLiteral("-tune") << QStringLiteral("animation");
        }
        if (officialImage || officialGif) {
            arguments << QStringLiteral("-crf") << QStringLiteral("18");
        } else {
            const SourceVideoInfo source = probeSourceVideo(
                QStandardPaths::findExecutable(QStringLiteral("ffprobe")),
                localPath);
            const int kbps = turris_media::videoBitrateKbps(
                source.kbps, source.framesPerSecond, source.width,
                source.height, targetSize.width(), targetSize.height(),
                static_cast<int>(officialFramesPerSecond));
            arguments << QStringLiteral("-b:v")
                      << QStringLiteral("%1k").arg(kbps);
        }
        arguments << QStringLiteral("-vf") << officialFilter
                  << QStringLiteral("-an")
                  << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
                  << QStringLiteral("-r") << framesPerSecond
                  << QStringLiteral("-fps_mode") << QStringLiteral("cfr")
                  << QStringLiteral("-profile:v") << QStringLiteral("main")
                  << QStringLiteral("-level:v") << QStringLiteral("4.1")
                  << QStringLiteral("-g") << framesPerSecond
                  << QStringLiteral("-bf") << QStringLiteral("0")
                  << QStringLiteral("-color_range") << QStringLiteral("pc")
                  << QStringLiteral("-colorspace") << QStringLiteral("bt709")
                  << QStringLiteral("-color_primaries") << QStringLiteral("bt709")
                  << QStringLiteral("-color_trc") << QStringLiteral("bt709")
                  << QStringLiteral("-x264-params")
                  << (officialGif
                          ? QStringLiteral(
                                "repeat-headers=1:annexb=1:aud=1:open-gop=0:"
                                "scenecut=0:b-pyramid=0:weightp=0:ref=3:"
                                "fullrange=on:colorprim=bt709:transfer=bt709:"
                                "colormatrix=bt709")
                          : QStringLiteral(
                                "repeat-headers=1:annexb=1:aud=1:b-pyramid=0:"
                                "weightp=0:ref=3:fullrange=on:colorprim=bt709:"
                                "transfer=bt709:colormatrix=bt709"));
        if (officialImage) {
            arguments << QStringLiteral("-frames:v") << QStringLiteral("1");
        }
    } else {
        arguments << QStringLiteral("-preset") << QStringLiteral("veryfast")
                  << QStringLiteral("-crf") << QStringLiteral("23")
                  << QStringLiteral("-vf") << filter
                  << QStringLiteral("-an");
    }
    arguments << QStringLiteral("-f") << QStringLiteral("h264")
              << QStringLiteral("-fs")
              << QString::number(kMediaPreparationOutputCapBytes)
              << mediaOutputPath;

    operationId_ = operationId;
    devicePath_ = devicePath;
    sourcePath_ = localPath;
    uploadPath_ = outputPath;
    rawMediaPath_ = rawMediaPath;
    remoteName_ = remoteName;
    stagedThumbnailTempPath_ = stagedThumbnailTempPath;
    stagedThumbnailPath_ = stagedThumbnailPath;
    stagedThumbnailSha256_.clear();
    preparedSha256_.clear();
    expectedSourceSha256_ = expectedSourceSha256;
    transform_ = profile.transform;
    preparationProfile_ = profile;
    productId_ = productId;
    turrisMediaKind_ = type == panorama::MediaType::Image
        ? turris_media::kImageKind
        : type == panorama::MediaType::Gif
            ? turris_media::kGifKind
            : turris_media::kVideoKind;
    generation_ = generation;
    processOutput_.clear();
    cancelling_ = false;
    preparationTimedOut_ = false;
    mediaPreparationDeadline_ =
        QDeadlineTimer(kMediaPreparationDeadlineMs);
    active_ = true;
    phase_ = PreparationPhase::Media;
    emit progress(operationId,
                  tr("Converting to printer-class H264..."), generation);
    process_->setProgram(ffmpeg);
    process_->setArguments(arguments);
    if (!startProcessIfCurrent()) {
        failPreparation(QString(), true);
        return;
    }
    processDeadlineTimer_->start(kMediaPreparationDeadlineMs);
}

void PrinterMediaPreparer::finishPreparation(int exitCode, bool normalExit) {
    if (!active_) {
        return;
    }
    processDeadlineTimer_->stop();
    processOutput_.append(process_->readAll());
    if (phase_ == PreparationPhase::Media) {
        finishMediaPreparation(exitCode, normalExit);
    } else if (phase_ == PreparationPhase::Thumbnail) {
        finishThumbnailPreparation(exitCode, normalExit);
    } else if (phase_ == PreparationPhase::FrameCount) {
        finishTurrisFrameCountPreparation(exitCode, normalExit);
    }
}

void PrinterMediaPreparer::finishMediaPreparation(int exitCode,
                                                  bool normalExit) {
    if (preparationTimedOut_) {
        failPreparation(tr("Conversion to printer-class H264 timed out"),
                        false);
        return;
    }
    const bool cancelled = cancelling_ || shuttingDown_;
    // The thumbnail and the frame count read the raw stream, never the
    // header-wrapped upload.
    const QString encodedMediaPath = preparesMediaHeader()
        ? rawMediaPath_
        : uploadPath_;
    const QFileInfo outputInfo(encodedMediaPath);
    if (!cancelled && outputInfo.exists() && outputInfo.isFile() &&
        outputInfo.size() >
            tryx::printer_media_file_integrity::kMaximumPreparedMediaBytes) {
        failPreparation(
            tr("Prepared H264 exceeds the supported upload size"), false);
        return;
    }
    const bool outputReady = !cancelled && normalExit && exitCode == 0 &&
                             outputInfo.exists() && outputInfo.isFile() &&
                             outputInfo.size() > 0;
    if (!outputReady) {
        QString detail = QString::fromLocal8Bit(processOutput_).trimmed();
        if (detail.size() > 1000) {
            detail = detail.right(1000);
        }
        failPreparation(
            detail.isEmpty()
                ? tr("Conversion to printer-class H264 failed")
                : tr("Conversion to printer-class H264 failed: %1").arg(detail),
            cancelled);
        return;
    }

    const QString activeOperationId = operationId_;
    const quint64 activeGeneration = generation_;
    const auto hashCancelled = [this, activeOperationId,
                                activeGeneration]() {
        if (mediaPreparationDeadline_.hasExpired()) {
            return true;
        }
        const quint64 gate = preparationGenerationGate_.load(
            std::memory_order_acquire);
        if (gate != 0 && gate != activeGeneration) {
            return true;
        }
        QMutexLocker locker(&preparationCancellationMutex_);
        return cancelledPreparationOperations_.contains(activeOperationId);
    };
    if (!preparesMediaHeader()) {
        preparedSha256_ = sha256File(uploadPath_, hashCancelled);
        if (preparedSha256_.isEmpty()) {
            if (mediaPreparationDeadline_.hasExpired()) {
                failPreparation(
                    tr("Conversion to printer-class H264 timed out"), false);
                return;
            }
            if (hashCancelled()) {
                failPreparation(QString(), true);
                return;
            }
            failPreparation(tr("Could not verify the prepared H264 file"), false);
            return;
        }
    }

    if (!expectedSourceSha256_.isEmpty()) {
        const SafeSourceHashResult sourceResult =
            hashRegularSourceFile(sourcePath_, hashCancelled);
        if (sourceResult.cancelled) {
            failPreparation(QString(), true);
            return;
        }
        if (!isSha256Hex(sourceResult.sha256) ||
            sourceResult.sha256 != expectedSourceSha256_) {
            failPreparation(
                sourceResult.error.isEmpty()
                    ? tr("Source media changed after content analysis")
                    : sourceResult.error,
                false);
            return;
        }
    }

    processOutput_.clear();
    preparationTimedOut_ = false;
    phase_ = PreparationPhase::Thumbnail;
    emit progress(operationId_, tr("Preparing a persistent preview..."),
                  generation_);
    QString thumbnailFilter = QStringLiteral("scale=384:-2");
    if (turrisMediaKind_ == turris_media::kGifKind) {
        thumbnailFilter += QLatin1Char(',') + tryxGifPreviewFrameFilter();
    }
    process_->setProgram(
        QStandardPaths::findExecutable(QStringLiteral("ffmpeg")));
    process_->setArguments(
        {QStringLiteral("-y"), QStringLiteral("-f"),
         QStringLiteral("h264"), QStringLiteral("-framerate"),
         QStringLiteral("30"), QStringLiteral("-i"), encodedMediaPath,
         QStringLiteral("-vf"), thumbnailFilter,
         QStringLiteral("-frames:v"), QStringLiteral("1"),
         QStringLiteral("-q:v"), QStringLiteral("4"),
         stagedThumbnailTempPath_});
    if (!startProcessIfCurrent()) {
        failPreparation(QString(), true);
        return;
    }
    processDeadlineTimer_->start(kThumbnailPreparationDeadlineMs);
}

void PrinterMediaPreparer::finishThumbnailPreparation(int exitCode,
                                                      bool normalExit) {
    if (preparationTimedOut_) {
        QFile::remove(stagedThumbnailTempPath_);
        QFile::remove(stagedThumbnailPath_);
        emit progress(
            operationId_,
            tr("Persistent preview timed out; continuing with a placeholder"),
            generation_);
        if (preparesMediaHeader()) {
            startTurrisFrameCountPreparation(QString());
        } else {
            completePreparation(QString());
        }
        return;
    }
    const bool cancelled = cancelling_ || shuttingDown_;
    if (cancelled) {
        failPreparation(QString(), true);
        return;
    }

    QString thumbnailSha256;
    const QFileInfo thumbnailInfo(stagedThumbnailTempPath_);
    if (normalExit && exitCode == 0 && thumbnailInfo.exists() &&
        thumbnailInfo.isFile() && thumbnailInfo.size() > 0) {
        QImageReader reader(stagedThumbnailTempPath_);
        if (reader.canRead()) {
            thumbnailSha256 = sha256File(stagedThumbnailTempPath_);
        }
    }
    if (thumbnailSha256.isEmpty() ||
        !QFile::rename(stagedThumbnailTempPath_, stagedThumbnailPath_)) {
        thumbnailSha256.clear();
        QFile::remove(stagedThumbnailTempPath_);
        QFile::remove(stagedThumbnailPath_);
    }
    if (preparesMediaHeader()) {
        startTurrisFrameCountPreparation(thumbnailSha256);
    } else {
        completePreparation(thumbnailSha256);
    }
}

bool PrinterMediaPreparer::preparesMediaHeader() const {
    return printerMediaUsesMediaHeader(
        productId_,
        turrisMediaKind_ == turris_media::kImageKind);
}

QSize PrinterMediaPreparer::preparedMediaSize() const {
    const std::optional<PrinterProductProfile> productProfile =
        printerProductProfileForId(productId_);
    if (!productProfile) {
        return {};
    }
    return printerMediaSizeForConversionIdentity(
        printerMediaConversionIdentity(*productProfile, preparationProfile_),
        *productProfile);
}

void PrinterMediaPreparer::startTurrisFrameCountPreparation(
    const QString &thumbnailSha256) {
    const OfficialMediaWording wording =
        officialMediaWording(productId_, turrisMediaKind_);
    const QString timedOut = preparationTimedOutMessage(wording);
    if (mediaPreparationDeadline_.hasExpired()) {
        failPreparation(timedOut, false);
        return;
    }
    const QString ffprobe =
        QStandardPaths::findExecutable(QStringLiteral("ffprobe"));
    if (ffprobe.isEmpty()) {
        failPreparation(ffprobeRequiredMessage(wording), false);
        return;
    }
    const qint64 remainingMs = mediaPreparationDeadline_.remainingTime();
    if (remainingMs <= 0) {
        failPreparation(timedOut, false);
        return;
    }

    stagedThumbnailSha256_ = thumbnailSha256;
    processOutput_.clear();
    preparationTimedOut_ = false;
    phase_ = PreparationPhase::FrameCount;
    emit progress(operationId_,
                  wording == OfficialMediaWording::Turris
                      ? tr("Counting exact Turris media frames...")
                  : wording == OfficialMediaWording::Still
                      ? tr("Checking the still image frame...")
                      : tr("Counting exact media frames..."),
                  generation_);
    process_->setProgram(ffprobe);
    process_->setArguments(
        {QStringLiteral("-v"), QStringLiteral("error"),
         QStringLiteral("-f"), QStringLiteral("h264"),
         QStringLiteral("-select_streams"), QStringLiteral("v:0"),
         QStringLiteral("-count_frames"), QStringLiteral("-show_entries"),
         QStringLiteral("stream=width,height,nb_read_frames"),
         QStringLiteral("-of"),
         QStringLiteral("default=noprint_wrappers=1"),
         rawMediaPath_});
    if (!startProcessIfCurrent()) {
        failPreparation(QString(), true);
        return;
    }
    processDeadlineTimer_->start(static_cast<int>(remainingMs));
}

bool PrinterMediaPreparer::startProcessIfCurrent() {
#ifdef TRYX_PROTOCOL_TESTING
    if (beforeProcessStartHookForTesting_) {
        beforeProcessStartHookForTesting_(phase_);
    }
#endif

    QMutexLocker startLocker(&preparationStartMutex_);
    if (shuttingDown_ || cancelling_) {
        return false;
    }
    const quint64 gate = preparationGenerationGate_.load(
        std::memory_order_acquire);
    if (gate != 0 && gate != generation_) {
        return false;
    }
    {
        QMutexLocker cancellationLocker(
            &preparationCancellationMutex_);
        if (cancelledPreparationOperations_.contains(operationId_)) {
            return false;
        }
    }
    process_->start();
    return true;
}

void PrinterMediaPreparer::finishTurrisFrameCountPreparation(
    int exitCode, bool normalExit) {
    const OfficialMediaWording wording =
        officialMediaWording(productId_, turrisMediaKind_);
    const bool turris = wording == OfficialMediaWording::Turris;
    if (preparationTimedOut_) {
        failPreparation(
            turris ? tr("Turris frame counting timed out")
            : wording == OfficialMediaWording::Still
                ? tr("Still image frame check timed out")
                : tr("Media frame counting timed out"),
            false);
        return;
    }
    const bool cancelled = cancelling_ || shuttingDown_;
    if (cancelled) {
        failPreparation(QString(), true);
        return;
    }
    const QSize mediaSize = preparedMediaSize();
    const turris_media::FrameCountProbeResult probe =
        mediaSize.isValid()
            ? turris_media::parseFrameCountProbe(
                  processOutput_, turrisMediaKind_,
                  static_cast<quint32>(mediaSize.width()),
                  static_cast<quint32>(mediaSize.height()))
            : turris_media::FrameCountProbeResult{};
    if (!normalExit || exitCode != 0 || !probe.valid) {
        QString detail = QString::fromLocal8Bit(processOutput_).trimmed();
        if (detail.size() > 1000) {
            detail = detail.right(1000);
        }
        if (turris) {
            failPreparation(
                detail.isEmpty()
                    ? tr("Could not determine the exact Turris frame count")
                    : tr("Could not determine the exact Turris frame count: %1")
                          .arg(detail),
                false);
        } else if (wording == OfficialMediaWording::Still) {
            failPreparation(
                detail.isEmpty()
                    ? tr("The prepared still image is not exactly one frame")
                    : tr("The prepared still image is not exactly one frame: %1")
                          .arg(detail),
                false);
        } else {
            failPreparation(
                detail.isEmpty()
                    ? tr("Could not determine the exact media frame count")
                    : tr("Could not determine the exact media frame count: %1")
                          .arg(detail),
                false);
        }
        return;
    }
    const quint64 frameCount = probe.frameCount;

    const QString activeOperationId = operationId_;
    const quint64 activeGeneration = generation_;
    const auto isCancelled = [this, activeOperationId,
                              activeGeneration]() {
        if (mediaPreparationDeadline_.hasExpired()) {
            return true;
        }
        const quint64 gate = preparationGenerationGate_.load(
            std::memory_order_acquire);
        if (gate != 0 && gate != activeGeneration) {
            return true;
        }
        QMutexLocker locker(&preparationCancellationMutex_);
        return cancelledPreparationOperations_.contains(activeOperationId);
    };
    emit progress(operationId_,
                  turris ? tr("Finalizing Turris media blob...")
                         : tr("Adding the media header..."),
                  generation_);
    const bool splitArea =
        preparationProfile_.target == QStringLiteral("SplitArea");
    const turris_media::WriteResult blob = turris_media::writeBlob(
        rawMediaPath_, uploadPath_, turrisMediaKind_, frameCount,
        static_cast<quint32>(mediaSize.width()),
        static_cast<quint32>(mediaSize.height()), splitArea, isCancelled);
    if (blob.sha256.isEmpty()) {
        if (mediaPreparationDeadline_.hasExpired()) {
            failPreparation(preparationTimedOutMessage(wording), false);
        } else if (blob.cancelled || isCancelled()) {
            failPreparation(QString(), true);
        } else {
            failPreparation(
                blob.error.isEmpty()
                    ? (turris ? tr("Could not finalize the Turris media blob")
                              : tr("Could not add the media header"))
                    : blob.error,
                false);
        }
        return;
    }
    const std::optional<PrinterProductProfile> productProfile =
        printerProductProfileForId(productId_);
    if (!productProfile ||
        productProfile->mediaContainer != PrinterMediaContainer::MxhdH264) {
        // MxhdH264 uploads check the container again right before the
        // upload; the PASE upload path sends raw files as they are, so
        // check its stills here.
        QFile written(uploadPath_);
        QString containerError;
        if (!written.open(QIODevice::ReadOnly) ||
            !turris_media::validateBlob(
                &written, written.size(), remoteName_,
                static_cast<quint32>(mediaSize.width()),
                static_cast<quint32>(mediaSize.height()), splitArea,
                &containerError)) {
            failPreparation(
                tr("The prepared still image failed its media header check: %1")
                    .arg(containerError.isEmpty() ? written.errorString()
                                                  : containerError),
                false);
            return;
        }
    }
    preparedSha256_ = blob.sha256;
    QFile::remove(rawMediaPath_);
    completePreparation(stagedThumbnailSha256_);
}

void PrinterMediaPreparer::completePreparation(
    QString thumbnailSha256) {
    // Keep an owned value: TURRIS passes stagedThumbnailSha256_, which the
    // state reset below clears before the prepared signal is delivered.
    const QString operationId = operationId_;
    const QString devicePath = devicePath_;
    const QString sourcePath = sourcePath_;
    const QString outputPath = uploadPath_;
    const QString remoteName = remoteName_;
    const QString preparedSha256 = preparedSha256_;
    const QString thumbnailPath = thumbnailSha256.isEmpty()
        ? QString()
        : stagedThumbnailPath_;
    const quint64 generation = generation_;

    deliveredPaths_.insert(outputPath);
    if (!thumbnailPath.isEmpty()) {
        deliveredPaths_.insert(thumbnailPath);
    }
    resetPreparationState();
    emit prepared(operationId, devicePath, sourcePath, outputPath,
                  remoteName, preparedSha256, thumbnailPath,
                  thumbnailSha256, generation);
    startPendingIfAvailable();
}

void PrinterMediaPreparer::failPreparation(const QString &message,
                                           bool cancelled) {
    const QString operationId = operationId_;
    const QString outputPath = uploadPath_;
    const QString rawMediaPath = rawMediaPath_;
    const QString thumbnailPath = stagedThumbnailPath_;
    const quint64 generation = generation_;
    if (!outputPath.isEmpty()) {
        QFile::remove(outputPath);
    }
    if (!rawMediaPath.isEmpty()) {
        QFile::remove(rawMediaPath);
    }
    if (!stagedThumbnailTempPath_.isEmpty()) {
        QFile::remove(stagedThumbnailTempPath_);
    }
    if (!thumbnailPath.isEmpty()) {
        QFile::remove(thumbnailPath);
    }
    resetPreparationState();
    if (!cancelled) {
        emit failed(operationId, message, generation);
    }
    startPendingIfAvailable();
}

void PrinterMediaPreparer::resetPreparationState() {
    const QString completedOperationId = operationId_;
    processDeadlineTimer_->stop();
    active_ = false;
    cancelling_ = false;
    preparationTimedOut_ = false;
    mediaPreparationDeadline_ = QDeadlineTimer();
    phase_ = PreparationPhase::Idle;
    operationId_.clear();
    devicePath_.clear();
    sourcePath_.clear();
    uploadPath_.clear();
    rawMediaPath_.clear();
    remoteName_.clear();
    stagedThumbnailTempPath_.clear();
    stagedThumbnailPath_.clear();
    stagedThumbnailSha256_.clear();
    preparedSha256_.clear();
    expectedSourceSha256_.clear();
    transform_ = tryxLegacyFitMediaTransform();
    preparationProfile_ =
        tryxFullFrameMediaPreparationProfile();
    productId_ = 0x1021;
    turrisMediaKind_ = 0;
    generation_ = 0;
    processOutput_.clear();
    if (!completedOperationId.isEmpty()) {
        QMutexLocker locker(&preparationCancellationMutex_);
        cancelledPreparationOperations_.remove(completedOperationId);
    }
}

void PrinterMediaPreparer::startPendingIfAvailable() {
    if (!hasPending_ || shuttingDown_) {
        hasPending_ = false;
        return;
    }
    const QString operationId = pendingOperationId_;
    const QString devicePath = pendingDevicePath_;
    const QString localPath = pendingLocalPath_;
    const QString expectedSourceSha256 =
        pendingExpectedSourceSha256_;
    const TryxRuntimeMediaPreparationProfileV1 profile =
        pendingPreparationProfile_;
    const bool recoveredVideo = pendingRecoveredVideo_;
    const quint16 productId = pendingProductId_;
    const quint64 generation = pendingGeneration_;
    hasPending_ = false;
    pendingOperationId_.clear();
    pendingDevicePath_.clear();
    pendingLocalPath_.clear();
    pendingExpectedSourceSha256_.clear();
    pendingTransform_ = tryxLegacyFitMediaTransform();
    pendingPreparationProfile_ =
        tryxFullFrameMediaPreparationProfile();
    pendingRecoveredVideo_ = false;
    pendingProductId_ = 0x1021;
    pendingGeneration_ = 0;
    startPreparation(operationId, devicePath, localPath,
                     expectedSourceSha256, generation, profile,
                     recoveredVideo, productId);
}

void PrinterMediaPreparer::cancelStale(quint64 currentGeneration) {
    requestGenerationCancellation(currentGeneration);
    if (hasPending_ && pendingGeneration_ != currentGeneration) {
        hasPending_ = false;
        pendingOperationId_.clear();
        pendingDevicePath_.clear();
        pendingLocalPath_.clear();
        pendingExpectedSourceSha256_.clear();
        pendingTransform_ = tryxLegacyFitMediaTransform();
        pendingPreparationProfile_ =
            tryxFullFrameMediaPreparationProfile();
        pendingRecoveredVideo_ = false;
        pendingProductId_ = 0x1021;
        pendingGeneration_ = 0;
    }
    if (active_ && generation_ != currentGeneration) {
        cancelling_ = true;
        process_->kill();
    }
}

void PrinterMediaPreparer::cancelOperation(const QString &operationId) {
    requestOperationCancellation(operationId);
    bool operationRemovedBeforeStart = false;
    if (hasPending_ && pendingOperationId_ == operationId) {
        hasPending_ = false;
        pendingOperationId_.clear();
        pendingDevicePath_.clear();
        pendingLocalPath_.clear();
        pendingExpectedSourceSha256_.clear();
        pendingTransform_ = tryxLegacyFitMediaTransform();
        pendingPreparationProfile_ =
            tryxFullFrameMediaPreparationProfile();
        pendingRecoveredVideo_ = false;
        pendingProductId_ = 0x1021;
        pendingGeneration_ = 0;
        operationRemovedBeforeStart = true;
    }
    if (active_ && operationId_ == operationId) {
        cancelling_ = true;
        process_->kill();
        return;
    }
    if (operationRemovedBeforeStart || !active_ ||
        operationId_ != operationId) {
        QMutexLocker locker(&preparationCancellationMutex_);
        cancelledPreparationOperations_.remove(operationId);
    }
}

void PrinterMediaPreparer::validateRetryCacheArtifact(
    const QString &validationToken,
    const QString &artifactPath, qint64 expectedSize,
    const QString &expectedSha256,
    quint64 expectedDevice, quint64 expectedInode) {
    const auto isCancelled = [this, validationToken]() {
        QMutexLocker locker(&retryValidationMutex_);
        return cancelledRetryValidations_.contains(validationToken);
    };
    const auto emitResult = [this, &validationToken](
                                bool valid, bool cancelled,
                                qint64 actualSize,
                                const QString &actualSha256,
                                quint64 actualDevice,
                                quint64 actualInode,
                                const QString &message) {
        emit retryCacheArtifactValidated(
            validationToken, valid, cancelled, actualSize,
            actualSha256, actualDevice, actualInode, message);
    };
    if (isCancelled()) {
        emitResult(
            false, true, 0, {}, 0, 0,
            tr("Retry-cache artifact validation was cancelled"));
        return;
    }
    if (validationToken.isEmpty() || artifactPath.isEmpty() ||
        expectedSize <= 0 ||
        expectedSize >
            tryx::printer_media_file_integrity::
                kMaximumPreparedMediaBytes ||
        !isSha256Hex(expectedSha256)) {
        emitResult(
            false, false, 0, {}, 0, 0,
            tr("Retry-cache artifact validation request is invalid"));
        return;
    }

    const auto result = hashPrivateRegularFile(
        artifactPath, expectedSize, isCancelled);
    if (result.cancelled) {
        emitResult(
            false, true, result.size, result.sha256,
            result.device, result.inode,
            tr("Retry-cache artifact validation was cancelled"));
        return;
    }
    const bool valid = result.error.isEmpty() &&
        result.size == expectedSize &&
        result.sha256 == expectedSha256 &&
        result.device == expectedDevice &&
        result.inode == expectedInode;
    emitResult(
        valid, false, result.size, result.sha256,
        result.device, result.inode,
        valid
            ? QString()
            : result.error.isEmpty()
                ? tr("Retry-cache artifact identity or hash changed")
                : result.error);
}

void PrinterMediaPreparer::releasePreparedFile(const QString &uploadPath) {
    deliveredPaths_.remove(uploadPath);
}

void PrinterMediaPreparer::shutdown() {
    if (shuttingDown_) {
        return;
    }
    shuttingDown_ = true;
    processDeadlineTimer_->stop();
    hasPending_ = false;
    pendingOperationId_.clear();
    pendingDevicePath_.clear();
    pendingLocalPath_.clear();
    pendingExpectedSourceSha256_.clear();
    pendingTransform_ = tryxLegacyFitMediaTransform();
    pendingPreparationProfile_ =
        tryxFullFrameMediaPreparationProfile();
    pendingRecoveredVideo_ = false;
    pendingProductId_ = 0x1021;
    pendingGeneration_ = 0;
    if (active_) {
        cancelling_ = true;
        process_->kill();
        process_->waitForFinished(3000);
        if (active_ && process_->state() == QProcess::NotRunning) {
            finishPreparation(process_->exitCode(),
                              process_->exitStatus() == QProcess::NormalExit);
        }
        if (active_) {
            QFile::remove(uploadPath_);
            QFile::remove(rawMediaPath_);
            QFile::remove(stagedThumbnailTempPath_);
            QFile::remove(stagedThumbnailPath_);
            resetPreparationState();
        }
    }
    for (const QString &path : std::as_const(deliveredPaths_)) {
        QFile::remove(path);
    }
    deliveredPaths_.clear();
}
