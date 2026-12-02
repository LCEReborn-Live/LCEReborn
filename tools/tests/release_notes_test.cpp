#include "../../launcher/ReleaseNotes.hpp"

#include <QBuffer>
#include <QColor>
#include <QGuiApplication>
#include <QTextBlock>
#include <QTextCursor>
#include <cstdio>

namespace
{
bool HasAnchor(const QTextDocument& document, const QString& name)
{
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next())
    {
        for (auto it = block.begin(); !it.atEnd(); ++it)
        {
            if (it.fragment().charFormat().anchorNames().contains(name))
                return true;
        }
    }
    return false;
}

int Fail(const char* message)
{
    std::fprintf(stderr, "FAIL: %s\n", message);
    return 1;
}
}

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    ReleaseNotesDocument notes;
    const QUrl release("https://github.com/LCEReborn-Live/LCEReborn/releases/tag/v1.3.7-beta.1");
    const QUrl picture("https://github.com/user-attachments/assets/example.png");
    const QUrl emoji("https://github.githubassets.com/images/icons/emoji/shipit.png");
    const QUrl relativePicture(
        "https://github.com/LCEReborn-Live/LCEReborn/raw/refs/tags/v1.3.7-beta.1/resources/pc/icon.png");
    const auto format = [&notes](const QString& text) { return notes.find(text).charFormat(); };
    notes.SetNotes(R"html(
        <h1>Release notes</h1><h2>Details</h2><h2>Details</h2>
        <p><strong>Heavy <em>Combined</em></strong> <em>Slanted</em> <del>Removed</del> <ins>Inserted</ins>
        <sub>Lowered</sub> <sup>Raised</sup><br>Next line</p>
        <blockquote>A quotation.</blockquote><pre><code>&lt;ins&gt;literal&lt;/ins&gt;</code></pre>
        <p><a href="#release-notes">Jump</a> <a href="/LCEReborn-Live/LCEReborn/issues/1">Reference</a>
        <a href="docs/pc-platform.md#building">Guide</a>
        <a href="https://github.com/octocat">@octocat</a> <!-- secret comment --> &#x1F44D;
        <img src="https://github.githubassets.com/images/icons/emoji/shipit.png" width="20"></p>
        <p><img src="/user-attachments/assets/example.png#preview" width="1600" height="900" alt="Screenshot"></p>
        <img src="https://github.com/user-attachments/assets/example.png">
        <img src="resources/pc/icon.png">
        <img src="file:///C:/test.png"><img src="https://unrecognized.example/image.png">
        <ul class="contains-task-list">
          <li class="task-list-item"><input type="checkbox" checked="">Completed</li>
          <li class="task-list-item"><input type="checkbox">Pending</li>
        </ul>
        <div class="markdown-alert markdown-alert-warning"><p class="markdown-alert-title">Warning</p>Watch out.</div>
        <p><code>#0969da<span class="ml-1 color-border-subtle" style="background-color: #0969da; height: 8px;"></span></code></p>
        <p><a name="user-content-custom-anchor"></a>Custom destination.
        <sup><a href="#user-content-fn-1" id="user-content-fnref-1">1</a></sup></p>
        <section class="footnotes"><ol><li id="user-content-fn-1"><p>Footnote text.</p></li></ol></section>
    )html", true, release);

    if (format("Heavy").fontWeight() < QFont::Bold || format("Combined").fontWeight() < QFont::Bold
        || !format("Combined").fontItalic() || !format("Slanted").fontItalic() || !format("Removed").fontStrikeOut()
        || !format("Inserted").fontUnderline() || format("Lowered").verticalAlignment() != QTextCharFormat::AlignSubScript
        || format("Raised").verticalAlignment() != QTextCharFormat::AlignSuperScript)
        return Fail("GitHub HTML emphasis, underline, or sub/superscript was lost");
    for (const auto& name : {"release-notes", "details-1", "user-content-custom-anchor", "user-content-fn-1",
                             "user-content-fnref-1"})
    {
        if (!HasAnchor(notes, name))
            return Fail(name);
    }
    if (format("Jump").anchorHref() != "#release-notes"
        || format("Reference").anchorHref() != "https://github.com/LCEReborn-Live/LCEReborn/issues/1"
        || format("Guide").anchorHref()
               != "https://github.com/LCEReborn-Live/LCEReborn/blob/v1.3.7-beta.1/docs/pc-platform.md#building")
        return Fail("release links were lost");
    const QString plain = notes.toPlainText();
    if (!plain.contains(QChar(0x2611)) || !plain.contains(QChar(0x2610)) || !plain.contains(QChar(0x25cf))
        || plain.contains("secret comment") || !plain.contains("<ins>literal</ins>")
        || format("Warning").foreground().color() != QColor("#7d4e00"))
        return Fail("task markers, alert, color swatch, literal code, or hidden comment rendered incorrectly");
    if (notes.Images() != QList<QUrl>({emoji, picture, relativePicture})
        || notes.Images(false) != QList<QUrl>({picture, relativePicture}))
        return Fail("cover selection, URL resolution, request deduplication, or image origin check");

    QImage source(1600, 900, QImage::Format_ARGB32);
    source.fill(Qt::magenta);
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    if (!source.save(&buffer, "PNG"))
        return Fail("could not encode test image");
    const QImage image = DecodeReleaseImage(buffer.data());
    if (image.size() != QSize(960, 540) || !DecodeReleaseImage("not an image").isNull()
        || !DecodeReleaseImage(QByteArray(kMaxReleaseImageBytes + 1, ' ')).isNull()
        || IsReleaseImageUrl(QUrl("https://githubusercontent.com.example.net/image.png"))
        || IsReleaseImageUrl(QUrl("http://github.com/image.png")))
        return Fail("image decoding, scale, or origin/size limits");
    notes.SetImage(picture, image);
    if (notes.resource(QTextDocument::ImageResource, picture).value<QImage>().size() != image.size())
        return Fail("loaded image is missing from the notes document");

    ReleaseNotesDocument markdown;
    markdown.SetNotes("# Heading\n\n__Bold__ _Italic_ ~~Removed~~ ![Preview](/user-attachments/assets/example.png)",
                      false, release);
    if (markdown.find("Bold").charFormat().fontWeight() < QFont::Bold
        || !markdown.find("Italic").charFormat().fontItalic()
        || !markdown.find("Removed").charFormat().fontStrikeOut() || markdown.Images() != QList<QUrl>({picture}))
        return Fail("cached Markdown fallback styling or image");

    std::puts("PASS: release notes styles, headings, anchors, tasks, alerts, and covers");
    return 0;
}
