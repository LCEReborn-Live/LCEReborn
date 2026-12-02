#include "ReleaseNotes.hpp"

#include <QBuffer>
#include <QImageReader>
#include <QRegularExpression>
#include <QSet>
#include <QTextBlock>
#include <QTextCursor>

namespace
{
// GitHub renders the Atom feed to HTML. Adapt the few elements that Qt's rich text omits.
QString GitHubHtml(QString html)
{
    static const QRegularExpression inserted(R"(<(/?)ins\b)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression checked(R"(<input\b(?=[^>]*\btype="checkbox")(?=[^>]*\schecked(?:\s|=|/?>))[^>]*>)");
    static const QRegularExpression unchecked(R"(<input\b(?=[^>]*\btype="checkbox")[^>]*>)");
    static const QRegularExpression linkId(R"re((<a\b[^>]*?)\sid="([^"]+)")re");
    static const QRegularExpression blockId(R"re((<(?:li|h[1-6]|p|div|section|span)\b[^>]*?)\sid="([^"]+)"([^>]*>))re");
    static const QRegularExpression swatch(
        R"re(<span\b[^>]*\bcolor-border-subtle\b[^>]*\bbackground-color:\s*([\w#(),.% -]+);[^>]*></span>)re");

    html.replace(inserted, "<\\1u");
    html.replace(checked, "&#x2611;");
    html.replace(unchecked, "&#x2610;");
    html.replace(linkId, "\\1 name=\"\\2\"");
    html.replace(blockId, "\\1\\3<a name=\"\\2\"></a>");
    html.replace(swatch, " <span style=\"color:\\1\">&#x25CF;</span>");
    return html;
}

const char* const kNotesStyle = R"css(
    blockquote { margin-left: 20px; color: #666; }
    pre { background-color: #e4e4e4; }
    code { font-family: monospace; }
    .markdown-alert-title { font-weight: bold; }
    .markdown-alert-note .markdown-alert-title { color: #0969da; }
    .markdown-alert-tip .markdown-alert-title { color: #1a7f37; }
    .markdown-alert-important .markdown-alert-title { color: #8250df; }
    .markdown-alert-warning .markdown-alert-title { color: #7d4e00; }
    .markdown-alert-caution .markdown-alert-title { color: #cf222e; }
    .task-list-item { list-style-type: none; }
)css";

QUrl ResolveReleaseUrl(const QUrl& release, const QUrl& target, bool image)
{
    const QString path = release.path();
    const QString marker = "/releases/tag/";
    const qsizetype tagPosition = path.indexOf(marker);
    if (!target.isRelative() || !target.authority().isEmpty() || target.path().isEmpty()
        || target.path().startsWith('/') || tagPosition < 0)
        return release.resolved(target);

    // Relative files in a release belong to the repository tree at its tag.
    QUrl root = release.adjusted(QUrl::RemoveQuery | QUrl::RemoveFragment);
    root.setPath(path.left(tagPosition) + (image ? "/raw/refs/tags/" : "/blob/")
                 + path.mid(tagPosition + marker.size()) + '/');
    const QUrl atRoot = QUrl("https://github.com/").resolved(target);
    return root.resolved(QUrl::fromEncoded(atRoot.toEncoded(QUrl::RemoveScheme | QUrl::RemoveAuthority).mid(1)));
}

void FormatNotes(QTextDocument& document)
{
    static const QRegularExpression punctuation(QStringLiteral("[^\\p{L}\\p{N}\\p{M} _-]"));
    QSet<QString> headingNames;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next())
    {
        const int heading = block.blockFormat().headingLevel();
        QTextCursor cursor(block);
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        QTextCharFormat font;
        font.setProperty(QTextFormat::FontSizeAdjustment, 0);
        font.setProperty(QTextFormat::FontPixelSize, heading > 0 ? 28 - 2 * heading : 18);
        cursor.mergeCharFormat(font);
        if (heading == 0)
            continue;

        QTextBlockFormat spacing = block.blockFormat();
        spacing.setTopMargin(10);
        spacing.setBottomMargin(4);
        cursor.setBlockFormat(spacing);

        const QString base = block.text().trimmed().toLower().remove(punctuation).replace(' ', '-');
        if (base.isEmpty() || block.length() < 2)
            continue;
        QString name = base;
        for (int suffix = 1; headingNames.contains(name); ++suffix)
            name = base + '-' + QString::number(suffix);
        headingNames.insert(name);

        cursor.setPosition(block.position());
        cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        QTextCharFormat anchor;
        anchor.setAnchor(true);
        QStringList names = cursor.charFormat().anchorNames();
        names.append(name);
        anchor.setAnchorNames(names);
        cursor.mergeCharFormat(anchor);
    }
}
}

void ReleaseNotesDocument::SetNotes(const QString& body, bool html, const QUrl& releaseUrl)
{
    setBaseUrl(releaseUrl);
    setDocumentMargin(0);
    setDefaultStyleSheet(kNotesStyle);
    if (body.trimmed().isEmpty())
        setPlainText("No notes for this release.");
    else if (html)
        setHtml(GitHubHtml(body));
    else
    {
        // Qt enables MD4C's underline extension, which treats _text_ as underline instead of italic.
        constexpr auto underline = static_cast<QTextDocument::MarkdownFeature>(0x4000);
        setMarkdown(body, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) & ~underline);
    }
    FormatNotes(*this);

    struct FragmentFormat
    {
        int position;
        int length;
        QTextCharFormat format;
    };
    QList<FragmentFormat> formats;
    for (QTextBlock block = begin(); block.isValid(); block = block.next())
    {
        for (auto it = block.begin(); !it.atEnd(); ++it)
        {
            const QTextFragment fragment = it.fragment();
            QTextCharFormat format = fragment.charFormat();
            if (format.isImageFormat())
            {
                // Fit artwork to the scrolling pane and keep inline icons small.
                QTextImageFormat image = format.toImageFormat();
                const QUrl url = ResolveReleaseUrl(baseUrl(), QUrl(image.name()), true).adjusted(QUrl::RemoveFragment);
                if (IsReleaseImageUrl(url))
                    image.setName(url.toString(QUrl::FullyEncoded));
                if (image.width() > 32 || image.height() > 32)
                {
                    image.clearProperty(QTextFormat::ImageWidth);
                    image.clearProperty(QTextFormat::ImageHeight);
                }
                image.setMaximumWidth(QTextLength(QTextLength::PercentageLength, 100));
                format = image;
            }
            const QUrl href(format.anchorHref());
            if (!href.isEmpty() && !href.path().isEmpty())
                format.setAnchorHref(ResolveReleaseUrl(baseUrl(), href, false).toString(QUrl::FullyEncoded));
            else if (!format.isImageFormat())
                continue;
            formats.append({fragment.position(), fragment.length(), format});
        }
    }
    for (const auto& entry : formats)
    {
        QTextCursor cursor(this);
        cursor.setPosition(entry.position);
        cursor.setPosition(entry.position + entry.length, QTextCursor::KeepAnchor);
        cursor.setCharFormat(entry.format);
    }
}

QList<QUrl> ReleaseNotesDocument::Images(bool includeInlineIcons) const
{
    QList<QUrl> urls;
    for (QTextBlock block = begin(); block.isValid(); block = block.next())
    {
        for (auto it = block.begin(); !it.atEnd(); ++it)
        {
            const QTextImageFormat format = it.fragment().charFormat().toImageFormat();
            if (!format.isValid() || (!includeInlineIcons && format.width() > 0 && format.width() <= 32))
                continue;
            const QUrl url = baseUrl().resolved(QUrl(format.name())).adjusted(QUrl::RemoveFragment);
            if (IsReleaseImageUrl(url) && !urls.contains(url))
                urls.append(url);
        }
    }
    return urls;
}

void ReleaseNotesDocument::SetImage(const QUrl& url, const QImage& image)
{
    addResource(QTextDocument::ImageResource, url, image);
    markContentsDirty(0, characterCount());
}

QVariant ReleaseNotesDocument::loadResource(int, const QUrl&)
{
    return {};
}

bool IsReleaseImageUrl(const QUrl& url)
{
    const QString host = url.host();
    return url.isValid() && url.scheme() == "https" && url.userInfo().isEmpty() && url.port(443) == 443
           && (host == "github.com" || host == "github.githubassets.com" || host.endsWith(".githubusercontent.com"));
}

QImage DecodeReleaseImage(const QByteArray& data)
{
    if (data.size() > kMaxReleaseImageBytes)
        return {};
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    const QByteArray format = reader.format();
    if (format != "png" && format != "jpeg" && format != "webp" && format != "gif")
        return {};
    const QSize size = reader.size();
    if (size.isEmpty() || qint64(size.width()) * size.height() > 24'000'000)
        return {};
    const QSize bounds(960, 720);
    if (size.width() > bounds.width() || size.height() > bounds.height())
        reader.setScaledSize(size.scaled(bounds, Qt::KeepAspectRatio));
    return reader.read();
}
