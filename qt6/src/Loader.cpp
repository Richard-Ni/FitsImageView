#include "Loader.h"

#include "DngLoader.h"
#include "FitsLoader.h"

#include <QFileInfo>

#include <stdexcept>

namespace fv {

LoadedImage loadImage(const QString& path)
{
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile())
        throw std::runtime_error("文件不存在或不是普通文件");

    const QString suffix = info.suffix().toLower();
    if (suffix == QLatin1String("dng"))
        return loadDng(info.absoluteFilePath());
    return loadFits(info.absoluteFilePath());
}

} // namespace fv
