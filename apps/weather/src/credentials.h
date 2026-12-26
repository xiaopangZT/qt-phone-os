#pragma once

#include <QByteArray>
#include <QString>

// 和风凭据，由 tools/weather-key.sh 放好。内容不能出现在日志、界面和错误文字里。
struct Credentials
{
    enum State { Ok, Missing, Invalid };

    QByteArray privateKeyPem;
    QByteArray kid;
    QByteArray sub;
    QByteArray iss;  // 可以为空
    QString host;

    // 读法与 tools/weather-leak-check.py 一致：每行 字段=值，# 开头是注释，不认识的写法一律报错
    static State load(const QString &dir, Credentials *out);

    bool operator==(const Credentials &o) const
    {
        return privateKeyPem == o.privateKeyPem && kid == o.kid && sub == o.sub && iss == o.iss && host == o.host;
    }
};
