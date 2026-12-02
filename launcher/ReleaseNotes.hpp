#ifndef LAUNCHER_RELEASENOTES_HPP
#define LAUNCHER_RELEASENOTES_HPP

#include <QImage>
#include <QTextDocument>
#include <QUrl>

class ReleaseNotesDocument : public QTextDocument
{
public:
    using QTextDocument::QTextDocument;

    void SetNotes(const QString& body, bool html, const QUrl& releaseUrl);
    QList<QUrl> Images(bool includeInlineIcons = true) const;
    void SetImage(const QUrl& url, const QImage& image);

protected:
    QVariant loadResource(int type, const QUrl& url) override;
};

constexpr qsizetype kMaxReleaseImageBytes = 8 * 1024 * 1024;
bool IsReleaseImageUrl(const QUrl& url);
QImage DecodeReleaseImage(const QByteArray& data);

#endif
