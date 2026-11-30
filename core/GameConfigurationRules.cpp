#include "GameConfigurationRules.h"
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <cmath>

static void initializeGameRulesResource()
{
    Q_INIT_RESOURCE(game_config_rules);
}

namespace {
constexpr int MaximumBytes = 1024*1024;
#ifdef Q_OS_WIN
constexpr auto PathCase = Qt::CaseInsensitive;
#else
constexpr auto PathCase = Qt::CaseSensitive;
#endif
using Values = QMap<QString, QJsonValue>;
QString scalar(const QJsonValue& value)
{
    if(value.isString())return value.toString();
    if(value.isBool())return value.toBool()?"true":"false";
    if(value.isDouble() && std::isfinite(value.toDouble()))return QString::number(value.toDouble(),'g',16);
    return {};
}
bool shortText(const QJsonValue& value, int maximum=160)
{
    return value.isString() && !value.toString().isEmpty() && value.toString().size()<=maximum
        && !value.toString().contains(QChar::Null) && !value.toString().contains('\n') && !value.toString().contains('\r');
}
bool onlyKeys(const QJsonObject& object, const QStringList& allowed)
{
    for(auto it=object.begin();it!=object.end();++it)if(!allowed.contains(it.key()))return false;
    return true;
}
bool validCondition(const QJsonValue& value, int depth=0)
{
    if(depth>4 || !value.isObject())return false;
    const auto object=value.toObject();
    if(object.contains("key"))return onlyKeys(object,{"key","equals"}) && shortText(object["key"])
        && (object["equals"].isString() || object["equals"].isBool() || object["equals"].isDouble())
        && scalar(object["equals"]).size()<=128;
    if(object.size()!=1)return false;
    const auto key=object.contains("all")?QString("all"):QString("any");
    const auto list=object[key].toArray();
    if(!object[key].isArray() || list.isEmpty() || list.size()>8)return false;
    for(const auto& item:list)if(!validCondition(item,depth+1))return false;
    return true;
}
bool condition(const QJsonValue& value, const Values& values)
{
    if(value.isUndefined())return true;
    const auto object=value.toObject();
    if(object.contains("key")) {
        const auto key=object["key"].toString();
        if(object["equals"].isBool() && !values.value(key).isBool())return false;
        if(object["equals"].isDouble() && !values.value(key).isDouble())return false;
        return values.contains(key) && !values[key].isNull() && scalar(values[key])==scalar(object["equals"]);
    }
    const bool all=object.contains("all");
    for(const auto& item:object[all?"all":"any"].toArray())if(condition(item,values)!=all)return !all;
    return all;
}
bool safeRelativePath(QString path)
{
    if(path.isEmpty() || path.size()>240 || path.contains('\\') || path.contains(':') || path.startsWith('/')
        || path.contains('*') || path.contains('?') || path.count("{user}")>1
        || path.contains(QRegularExpression("[<>|\"\\x00-\\x1f]")))return false;
    for(const auto& segment:path.split('/')) {
        if(segment.isEmpty() || segment=="." || segment=="..")return false;
        QString literal=segment; literal.remove("{project}"); literal.remove("{user}");
        if(literal.contains('{') || literal.contains('}') || literal.contains(QChar::Null))return false;
        if(segment.contains("{user}") && segment!="{user}")return false;
    }
    return true;
}
bool validStrings(const QJsonValue& value, int maximum=128)
{
    if(!value.isArray() || value.toArray().isEmpty() || value.toArray().size()>maximum)return false;
    for(const auto& item:value.toArray())if(!shortText(item))return false;
    return true;
}
bool validRule(const QJsonObject& rule)
{
    if(!onlyKeys(rule,{"id","game","executables","priority","names","parser","locations","outputs","notes"})
        || !shortText(rule["id"],64) || !QRegularExpression("^[a-z0-9-]+$").match(rule["id"].toString()).hasMatch()
        || !validStrings(rule["executables"],16) || !rule["priority"].isDouble()
        || rule["priority"].toDouble()!=rule["priority"].toInt() || rule["priority"].toInt()<0 || rule["priority"].toInt()>100)return false;
    if(rule.contains("game") && !shortText(rule["game"]))return false;
    for(const auto& pattern:rule["executables"].toArray())
        if(!QRegularExpression("^[A-Za-z0-9_.*? -]+$").match(pattern.toString()).hasMatch())return false;
    if(rule.contains("names")) {
        if(!rule["names"].isArray() || rule["names"].toArray().size()>16)return false;
        for(const auto& item:rule["names"].toArray()) {
            const auto name=item.toObject();
            if(!onlyKeys(name,{"executable","name"}) || !shortText(name["executable"]) || !shortText(name["name"]))return false;
        }
    }
    const auto parser=rule["parser"].toObject();
    if(!onlyKeys(parser,{"format","root","sections"}) || !QStringList{"ini","json","keyvalues"}.contains(parser["format"].toString()))return false;
    if(parser["format"]=="keyvalues" && !shortText(parser["root"]))return false;
    if(parser["format"]=="ini") {
        if(!parser["sections"].isObject() || parser["sections"].toObject().isEmpty() || parser["sections"].toObject().size()>16)return false;
        const auto sections=parser["sections"].toObject();
        for(auto it=sections.begin();it!=sections.end();++it) {
            const auto selector=it.value().toObject();
            if(it.key().isEmpty() || it.key().size()>80 || it.key().contains('/') || selector.size()!=1
                || !(shortText(selector["exact"]) || shortText(selector["suffix"])))return false;
        }
    }
    if(!rule["locations"].isArray() || rule["locations"].toArray().isEmpty() || rule["locations"].toArray().size()>16)return false;
    for(const auto& item:rule["locations"].toArray()) {
        const auto location=item.toObject();
        if(!onlyKeys(location,{"root","path"}) || !QStringList{"localAppData","roaming","home","executableDirectory","unrealProject","steamUser"}.contains(location["root"].toString())
            || !location["path"].isString() || !safeRelativePath(location["path"].toString()))return false;
    }
    // 留出四项来源元数据，使冻结快照始终满足历史加载器的64项上限。
    if(!rule["outputs"].isArray() || rule["outputs"].toArray().isEmpty() || rule["outputs"].toArray().size()>60)return false;
    for(const auto& item:rule["outputs"].toArray()) {
        const auto output=item.toObject(); const auto kind=output["kind"].toString();
        if(!onlyKeys(output,{"kind","key","x","y","label","field","when","values","min","max","keys","minimumCount","mixed","cases","lowercase"})
            || !QStringList{"enum","integer","resolution","uniform","choice"}.contains(kind)
            || (!output.contains("label") && !output.contains("field")))return false;
        if(output.contains("label") && (!shortText(output["label"],80) || QStringList{"来源文件","读取时间","识别规则","规则库版本"}.contains(output["label"].toString())))return false;
        if(output.contains("field") && !QStringList{"resolution","preset","rayTracing","rtPreset","upscaling","quality"}.contains(output["field"].toString()))return false;
        if(output.contains("when") && !validCondition(output["when"]))return false;
        if(output.contains("lowercase") && !output["lowercase"].isBool())return false;
        if(kind=="resolution") { if(!shortText(output["x"]) || !shortText(output["y"]))return false; }
        else if(kind=="choice") {
            if(!output["cases"].isArray() || output["cases"].toArray().isEmpty() || output["cases"].toArray().size()>16)return false;
            for(const auto& option:output["cases"].toArray())if(!onlyKeys(option.toObject(),{"when","value"})
                || !validCondition(option.toObject()["when"]) || !shortText(option.toObject()["value"]))return false;
        } else if(kind=="uniform") {
            if(!validStrings(output["keys"],32) || !output["minimumCount"].isDouble() || output["minimumCount"].toInt()<1
                || output["minimumCount"].toInt()>output["keys"].toArray().size() || !shortText(output["mixed"]))return false;
        } else if(!shortText(output["key"]))return false;
        if(kind=="integer" && (!output["min"].isDouble() || !output["max"].isDouble()
            || output["min"].toDouble()!=output["min"].toInt() || output["max"].toDouble()!=output["max"].toInt()
            || output["min"].toInt() < -32768 || output["max"].toInt()>65536 || output["min"].toInt()>output["max"].toInt()))return false;
        if(kind=="enum" || kind=="uniform" || output.contains("values")) {
            if(!output["values"].isObject() || output["values"].toObject().isEmpty() || output["values"].toObject().size()>64)return false;
            const auto values=output["values"].toObject();
            for(auto it=values.begin();it!=values.end();++it)if(it.key().isEmpty() || it.key().size()>128 || !shortText(it.value()))return false;
        }
    }
    return !rule.contains("notes") || validStrings(rule["notes"],12);
}

// 有界 KeyValues 递归下降解析器。重复键失效，未消费的尾部和截断结构整体拒绝。
class KeyValuesReader
{
    QString text; int position=0, entries=0; Values& values;
    QString token() {
        while(position<text.size()) {
            if(text[position].isSpace()){++position;continue;}
            if(text.mid(position,2)=="//") {while(position<text.size() && text[position]!='\n')++position;continue;}
            break;
        }
        if(position==text.size())return {};
        const auto character=text[position++];
        if(character=='{' || character=='}')return QString(character);
        if(character!='"')return "!invalid";
        QString value;
        while(position<text.size()) {
            auto next=text[position++];
            if(next=='"')return "s:"+value;
            if(next=='\\') {if(position==text.size())return "!invalid"; next=text[position++];}
            if(next=='\n' || next=='\r')return "!invalid";
            value+=next;
        }
        return "!invalid";
    }
    bool object(const QString& prefix, int depth) {
        if(depth>12)return false;
        QSet<QString> seen;
        for(;;) {
            const auto key=token(); if(key=="}")return true;
            if(!key.startsWith("s:") || ++entries>4096 || seen.contains(key))return false;
            seen.insert(key); const auto value=token(); const auto name=prefix+key.mid(2);
            if(key.mid(2).contains('/'))return false;
            if(value=="{") {if(!object(name+'/',depth+1))return false;}
            else if(value.startsWith("s:"))values[name]=value.mid(2);
            else return false;
        }
    }
public:
    KeyValuesReader(const QByteArray& bytes, Values& output):text(QString::fromUtf8(bytes)),values(output) {
        if(text.startsWith(QChar(0xfeff)))text.remove(0,1);
    }
    bool read(const QString& root) {return token().compare("s:"+root,Qt::CaseInsensitive)==0 && token()=="{" && object({},0) && token().isEmpty();}
};
// QJsonDocument 默认覆盖重复成员；先检查原始结构，避免冲突字段伪装成唯一证据。
class UniqueJsonReader
{
    QByteArray text; qsizetype position=0; int nodes=0;
    void space(){while(position<text.size() && (text[position]==' ' || text[position]=='\n' || text[position]=='\r' || text[position]=='\t'))++position;}
    bool string(QString& decoded) {
        if(position>=text.size() || text[position]!='"')return false;
        const auto start=position++;
        while(position<text.size()) {
            const auto ch=text[position++];
            if(ch=='\\'){if(position==text.size())return false;++position;continue;}
            if(ch=='"') {
                QJsonParseError error;
                const auto doc=QJsonDocument::fromJson("["+text.mid(start,position-start)+"]",&error);
                if(error.error!=QJsonParseError::NoError)return false;
                decoded=doc.array().first().toString();return true;
            }
        }
        return false;
    }
    bool value(int depth) {
        space();if(depth>24 || ++nodes>16384 || position>=text.size())return false;
        const char ch=text[position];
        if(ch=='{' || ch=='[') {
            ++position;space();const char end=ch=='{'?'}':']';QSet<QString> keys;
            if(position<text.size() && text[position]==end){++position;return true;}
            for(;;) {
                if(ch=='{') {
                    QString key;if(!string(key) || keys.contains(key))return false;keys.insert(key);
                    space();if(position>=text.size() || text[position++]!=':')return false;
                }
                if(!value(depth+1))return false;space();if(position>=text.size())return false;
                const char next=text[position++];if(next==end)return true;if(next!=',')return false;space();
            }
        }
        if(ch=='"'){QString ignored;return string(ignored);}
        const auto start=position;
        while(position<text.size() && text[position]!=',' && text[position]!=']' && text[position]!='}'
              && text[position]!=' ' && text[position]!='\n' && text[position]!='\r' && text[position]!='\t')++position;
        return position>start;
    }
public:
    explicit UniqueJsonReader(QByteArray bytes):text(std::move(bytes)){if(text.startsWith("\xef\xbb\xbf"))text.remove(0,3);}
    bool read(){if(!value(0))return false;space();return position==text.size();}
};
bool flattenJson(const QJsonObject& object, const QString& prefix, Values& values, int depth=0)
{
    if(depth>12 || values.size()>4096)return false;
    for(auto it=object.begin();it!=object.end();++it) {
        if(it.key().contains('/'))return false;
        if(it.value().isObject()) {if(!flattenJson(it.value().toObject(),prefix+it.key()+'/',values,depth+1))return false;}
        else if(!it.value().isArray() && !it.value().isNull())values[prefix+it.key()]=it.value();
    }
    return values.size()<=4096;
}
bool parseValues(const QByteArray& bytes, const QJsonObject& parser, Values& values)
{
    if(bytes.size()>MaximumBytes || bytes.contains('\0'))return false;
    const auto format=parser["format"].toString();
    if(format=="keyvalues")return KeyValuesReader(bytes,values).read(parser["root"].toString());
    if(format=="json") {
        QJsonParseError error; const auto document=QJsonDocument::fromJson(bytes,&error);
        return error.error==QJsonParseError::NoError && document.isObject() && UniqueJsonReader(bytes).read()
            && flattenJson(document.object(),{},values);
    }
    QString section; const auto selectors=parser["sections"].toObject();
    auto text=QString::fromUtf8(bytes); if(text.startsWith(QChar(0xfeff)))text.remove(0,1);
    for(auto line:text.split('\n')) {
        line=line.trimmed(); if(line.isEmpty() || line.startsWith(';') || line.startsWith('#'))continue;
        if(line.startsWith('[')) {if(!line.endsWith(']'))return false; section=line.mid(1,line.size()-2);continue;}
        const auto equal=line.indexOf('='); if(equal<=0)return false;
        for(auto it=selectors.begin();it!=selectors.end();++it) {
            const auto select=it.value().toObject();
            const bool matches=select.contains("exact") ? section==select["exact"].toString()
                : section.endsWith(select["suffix"].toString(),Qt::CaseInsensitive);
            if(!matches)continue;
            const auto key=it.key()+'/'+line.left(equal).trimmed();
            if(values.contains(key))values[key]=QJsonValue(); else values[key]=line.mid(equal+1).trimmed();
            if(values.size()>4096)return false;
        }
    }
    return true;
}
DetectedGameConfiguration parseRule(const QByteArray& bytes, const QJsonObject& rule)
{
    DetectedGameConfiguration result; Values values;
    if(!parseValues(bytes,rule["parser"].toObject(),values)) {result.notes<<"配置结构无效或超过1MiB，未自动填写";return result;}
    QSet<QString> invalidFields,invalidDetails;
    auto put=[](QMap<QString,QString>& target,QSet<QString>& invalid,const QString& key,const QString& value) {
        if(key.isEmpty() || value.isEmpty() || invalid.contains(key))return;
        if(target.contains(key) && target[key]!=value){target.remove(key);invalid.insert(key);}else target[key]=value;
    };
    for(const auto& item:rule["outputs"].toArray()) {
        const auto output=item.toObject(); if(!condition(output["when"],values))continue;
        const auto kind=output["kind"].toString(); const auto mapping=output["values"].toObject();
        auto raw=scalar(values.value(output["key"].toString())); if(output["lowercase"].toBool())raw=raw.toLower();
        QString value;
        if(kind=="resolution") {
            bool okX=false,okY=false; const auto x=scalar(values.value(output["x"].toString())).toInt(&okX);
            const auto y=scalar(values.value(output["y"].toString())).toInt(&okY);
            if(okX && okY && x>=320 && x<=32768 && y>=200 && y<=32768)value=QString("%1x%2").arg(x).arg(y);
        } else if(kind=="enum")value=mapping.value(raw).toString();
        else if(kind=="integer") {
            bool ok=false; const auto number=raw.toInt(&ok);
            if(ok && number>=output["min"].toInt() && number<=output["max"].toInt()) {
                const auto normalized=QString::number(number); const auto mapped=mapping.value(normalized).toString();
                value=mapped.isEmpty()?QString("配置值 %1（未映射）").arg(normalized):QString("%1（配置值 %2）").arg(mapped,normalized);
            }
        } else if(kind=="choice") {
            int count=0; for(const auto& option:output["cases"].toArray())if(condition(option.toObject()["when"],values)) {
                value=option.toObject()["value"].toString();++count;
            }
            if(count!=1)value.clear();
        } else if(kind=="uniform") {
            QString common; int count=0; bool uniform=true,unknown=false;
            for(const auto& key:output["keys"].toArray()) {
                if(!values.contains(key.toString()))continue;
                const auto candidate=mapping.value(scalar(values[key.toString()])).toString();
                // 未映射或冲突的值表示证据不足，不能把它当作已确认的自定义档位。
                if(candidate.isEmpty()){unknown=true;continue;}
                if(!common.isEmpty() && candidate!=common)uniform=false;
                common=candidate;++count;
            }
            if(!unknown && count>=output["minimumCount"].toInt())value=uniform?common:output["mixed"].toString();
        }
        if(output["field"]=="rayTracing" && value!="true" && value!="false")continue;
        put(result.fields,invalidFields,output["field"].toString(),value);
        put(result.details,invalidDetails,output["label"].toString(),value);
    }
    for(const auto& note:rule["notes"].toArray())result.notes<<note.toString();
    result.notes<<"读取的是本地已保存配置，不证明游戏当前已应用";
    return result;
}
QJsonObject catalog(const QString& path, QString& origin, QString& warning)
{
    auto result=GameConfigurationRules::builtinCatalog(); origin="内置";
    if(path.isEmpty() || !QFileInfo::exists(path))return result;
    QFile file(path); QJsonObject update; QString error;
    if(!file.open(QIODevice::ReadOnly) || file.size()>MaximumBytes
        || !GameConfigurationRules::validateCatalog(file.read(MaximumBytes+1),update,error)
        || update["revision"].toInt()<result["revision"].toInt()) {
        warning="外部规则无效或版本过旧，已使用内置规则："+error;return result;
    }
    auto rules=result["rules"].toArray();
    for(const auto& replacement:update["rules"].toArray()) {
        bool found=false;
        for(int i=0;i<rules.size();++i)if(rules[i].toObject()["id"]==replacement.toObject()["id"]) {rules[i]=replacement;found=true;break;}
        if(!found)rules.append(replacement);
    }
    if(rules.size()>128){warning="合并规则过多，已使用内置规则";return result;}
    result["rules"]=rules;result["revision"]=update["revision"];origin="用户更新";return result;
}
bool matches(const QString& pattern, const QString& executable)
{
    return QRegularExpression(QRegularExpression::wildcardToRegularExpression(pattern),QRegularExpression::CaseInsensitiveOption).match(executable).hasMatch();
}
QString nearestDirectory(QString path)
{
    for(int i=0;i<24;++i) {
        if(QDir(path).exists())return QDir(path).absolutePath();
        const auto parent=QFileInfo(path).absolutePath();if(parent==path)break;path=parent;
    }
    return {};
}
QString projectKey(QString name)
{
    // 只消除分隔符差异；不做子串/相似度匹配，避免把另一款游戏认作当前游戏。
    name.remove(QRegularExpression("[\\s_-]+"));
    return name.toCaseFolded();
}
bool projectSegment(const QString& name)
{
    return safeRelativePath(name) && !name.contains('/') && !name.contains('{') && !name.contains('}');
}
}

QString GameConfigurationRules::defaultCatalogPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/game-rules/catalog.json";
}
QJsonObject GameConfigurationRules::builtinCatalog()
{
    static const QJsonObject result=[] {
        initializeGameRulesResource(); QFile file(":/resources/game-config-rules.json"); file.open(QIODevice::ReadOnly);
        return QJsonDocument::fromJson(file.readAll()).object();
    }();
    return result;
}
bool GameConfigurationRules::validateCatalog(const QByteArray& bytes, QJsonObject& output, QString& error)
{
    error.clear(); output={};
    auto fail=[&](const QString& message){error=message;return false;};
    if(bytes.size()>MaximumBytes)return fail("规则文件超过1MiB");
    QJsonParseError parseError; const auto document=QJsonDocument::fromJson(bytes,&parseError);
    if(parseError.error!=QJsonParseError::NoError || !document.isObject() || !UniqueJsonReader(bytes).read())return fail("规则JSON无效、过深或包含重复成员");
    const auto object=document.object();
    if(!onlyKeys(object,{"schemaVersion","revision","rules"}) || object["schemaVersion"]!=1
        || !object["revision"].isDouble() || object["revision"].toInt()<1 || object["revision"].toDouble()!=object["revision"].toInt())return fail("不支持的规则格式或版本");
    if(!object["rules"].isArray() || object["rules"].toArray().isEmpty() || object["rules"].toArray().size()>128)return fail("规则数量无效");
    QSet<QString> ids;
    for(const auto& item:object["rules"].toArray()) {
        const auto rule=item.toObject();
        if(!validRule(rule) || ids.contains(rule["id"].toString()))return fail("规则定义无效或ID重复："+rule["id"].toString().left(64));
        ids.insert(rule["id"].toString());
    }
    output=object; return true;
}
QString GameConfigurationRules::catalogSummary(const QString& path)
{
    QString origin,warning;const auto library=catalog(path,origin,warning);
    return QString("规则库 v%1 · %2%3").arg(library["revision"].toInt()).arg(origin,
        warning.isEmpty()?QString():QString("（外部规则无效，已回退）"));
}
bool GameConfigurationRules::importCatalog(const QString& source, QString& error, const QString& destination)
{
    QFile file(source);
    if(!file.open(QIODevice::ReadOnly)){error="无法打开规则文件";return false;}
    const auto bytes=file.read(MaximumBytes+1);file.close();
    return installCatalog(bytes,error,destination);
}
int GameConfigurationRules::revision(const QString& path)
{
    QString origin,warning;return catalog(path,origin,warning)["revision"].toInt();
}
bool GameConfigurationRules::installCatalog(const QByteArray& input, QString& error,const QString& destination)
{
    QJsonObject update;
    if(!validateCatalog(input,update,error)) {
        if(error.isEmpty())error="规则文件超过1MiB";return false;
    }
    QString origin,warning; const auto current=catalog(destination,origin,warning);
    if(update["revision"].toInt()<=current["revision"].toInt()){error="请选择比当前规则库更新的版本";return false;}
    // 更新文件是完整的用户覆盖集合；不能无声丢掉上次添加的独立游戏适配。
    QString oldOrigin,oldWarning; QJsonObject previous;
    QFile old(destination);
    if(old.open(QIODevice::ReadOnly) && old.size()<=MaximumBytes)validateCatalog(old.read(MaximumBytes+1),previous,oldWarning);
    // Windows 下读句柄未关闭会阻止 QSaveFile 用原子重命名替换现有规则。
    old.close();
    QSet<QString> newIds; for(const auto& item:update["rules"].toArray())newIds.insert(item.toObject()["id"].toString());
    auto mergedIds=newIds;
    for(const auto& item:builtinCatalog()["rules"].toArray())mergedIds.insert(item.toObject()["id"].toString());
    if(mergedIds.size()>128){error="合并规则数量超过128项";return false;}
    for(const auto& item:previous["rules"].toArray())if(!newIds.contains(item.toObject()["id"].toString())) {
        error="新规则库缺少已导入的规则："+item.toObject()["id"].toString();return false;
    }
    if(!QDir().mkpath(QFileInfo(destination).absolutePath())){error="无法创建规则目录";return false;}
    QSaveFile target(destination);
    const auto bytes=QJsonDocument(update).toJson();
    if(!target.open(QIODevice::WriteOnly) || target.write(bytes)!=bytes.size() || !target.commit()) {
        error="规则写入失败，原规则保持不变";return false;
    }
    return true;
}
DetectedGameConfiguration GameConfigurationRules::parseBuiltin(const QString& id, const QByteArray& bytes)
{
    for(const auto& item:builtinCatalog()["rules"].toArray())if(item.toObject()["id"]==id)return parseRule(bytes,item.toObject());
    return {};
}
DetectedGameConfiguration GameConfigurationRules::detect(const GameConfigurationContext& context, const QString& catalogPath)
{
    DetectedGameConfiguration result; QString warning;
    const auto library=catalog(catalogPath,result.ruleOrigin,warning);
    result.ruleVersion=QString::number(library["revision"].toInt());
    if(!warning.isEmpty())result.notes<<warning;
    if(!catalogPath.isEmpty()) {
        result.watchPaths<<nearestDirectory(QFileInfo(catalogPath).absolutePath());
        if(QFileInfo::exists(catalogPath))result.watchPaths<<catalogPath;
    }
    const QFileInfo executable(context.executable); QJsonObject selected; int priority=-1,count=0;
    for(const auto& item:library["rules"].toArray()) {
        const auto rule=item.toObject(); bool matched=false;
        for(const auto& pattern:rule["executables"].toArray())if(matches(pattern.toString(),executable.fileName()))matched=true;
        const int candidate=rule["priority"].toInt();
        if(!matched || candidate<priority)continue;
        if(candidate>priority){selected=rule;priority=candidate;count=1;}else ++count;
    }
    if(count!=1){result.notes<<"未找到唯一匹配的游戏规则，请手动确认";return result;}
    result.ruleId=selected["id"].toString();
    QString game=selected["game"].toString();
    for(const auto& item:selected["names"].toArray())if(matches(item.toObject()["executable"].toString(),executable.fileName()))game=item.toObject()["name"].toString();
    if(!game.isEmpty())result.fields["game"]=game;
    QString project=executable.completeBaseName();
    project.remove(QRegularExpression("-Win64-(Shipping|Development)$",QRegularExpression::CaseInsensitiveOption));
    if(!QRegularExpression("^[A-Za-z0-9_ .-]+$").match(project).hasMatch() || project=="." || project=="..")project.clear();
    QMap<QString,QStringList> roots{{"localAppData",{context.localAppData}},{"home",{context.homeDirectory}},
        {"roaming",{context.roamingDirectory.isEmpty()?context.homeDirectory+"/AppData/Roaming":context.roamingDirectory}},
        {"executableDirectory",{executable.absolutePath()}}};
    QDir directory=executable.dir();
    // 可执行文件必须位于标准 Binaries/Win64 结构才能推导项目根目录。
    if(directory.dirName().compare("Win64",Qt::CaseInsensitive)==0 && directory.cdUp()
        && directory.dirName().compare("Binaries",Qt::CaseInsensitive)==0 && directory.cdUp())roots["unrealProject"]={directory.absolutePath()};
    QStringList localProjects;
    if(!project.isEmpty())localProjects<<project;
    // UE 工程名可能与启动程序名不同。只索引 LocalAppData 的一层目录，且仅用于标准 UE 结构。
    if(result.ruleId=="unreal" && !roots.value("unrealProject").isEmpty() && !context.localAppData.isEmpty()) {
        const auto folder=directory.dirName();
        if(projectSegment(folder))localProjects<<folder;
        QSet<QString> keys;
        for(const auto& name:localProjects)if(!projectKey(name).isEmpty())keys.insert(projectKey(name));
        result.watchPaths<<nearestDirectory(context.localAppData);
        QDirIterator entries(context.localAppData,QDir::Dirs|QDir::NoDotAndDotDot|QDir::Hidden);
        int scanned=0;
        while(entries.hasNext()) {
            entries.next();
            if(++scanned>512){result.notes<<"游戏配置目录索引超过512项，无法完整排除来源歧义";return result;}
            const auto name=entries.fileName();
            if(projectSegment(name) && keys.contains(projectKey(name)))localProjects<<name;
        }
    }
    localProjects.removeDuplicates();
    bool usesSteam=false;
    for(const auto& item:selected["locations"].toArray())if(item.toObject()["root"]=="steamUser")usesSteam=true;
    if(usesSteam && !context.steamDirectory.isEmpty()) {
        const auto users=QDir(context.steamDirectory).filePath("userdata");
        // 当前账户优先；它没有文件时不回退到其它账户，更不按修改时间猜。
        if(context.activeSteamUser)roots["steamUser"]={users+'/'+QString::number(context.activeSteamUser)};
        else {
            const auto accounts=QDir(users).entryList(QDir::Dirs|QDir::NoDotAndDotDot);
            if(accounts.size()>64){result.notes<<"Steam账户过多且未确认当前账户";return result;}
            for(const auto& account:accounts)if(QRegularExpression("^[0-9]+$").match(account).hasMatch())roots["steamUser"]<<users+'/'+account;
        }
    }
    QStringList candidates;
    for(const auto& item:selected["locations"].toArray()) {
        const auto location=item.toObject(); const auto pattern=location["path"].toString();
        QStringList relativePaths;
        if(pattern.contains("{project}")) {
            const auto names=location["root"]=="localAppData"?localProjects:QStringList{project};
            for(const auto& name:names)if(!name.isEmpty()) {
                auto path=pattern;relativePaths<<path.replace("{project}",name);
            }
        } else relativePaths<<pattern;
        for(const auto& path:relativePaths)
        for(const auto& root:roots.value(location["root"].toString())) {
            if(root.isEmpty())continue;
            QStringList paths;
            if(path.contains("{user}")) {
                const auto parts=path.split("{user}"); const auto parent=QDir(root).filePath(parts[0]);
                const auto users=QDir(parent).entryList(QDir::Dirs|QDir::NoDotAndDotDot);
                result.watchPaths<<nearestDirectory(parent);
                if(users.size()>64){result.notes<<"配置账户目录过多，无法可靠识别";return result;}
                for(const auto& user:users)paths<<QDir(parent).filePath(user)+parts[1];
            } else paths<<QDir(root).filePath(path);
            for(const auto& candidate:paths) {
                result.watchPaths<<nearestDirectory(QFileInfo(candidate).absolutePath());
                if(!QFileInfo(candidate).isFile())continue;
                const auto canonical=QFileInfo(candidate).canonicalFilePath(); const auto base=QFileInfo(root).canonicalFilePath();
                // 规则不能借配置目录中的符号链接跨到根目录之外。
                if(!base.isEmpty() && canonical.startsWith(base+'/',PathCase)
                    && !candidates.contains(canonical,PathCase))candidates<<canonical;
            }
        }
    }
    candidates.removeDuplicates(); result.watchPaths.removeAll(QString{});result.watchPaths.removeDuplicates();
    // 多份配置可能属于不同用户或不同游戏版本，不能仅凭最新修改时间猜当前使用者。
    if(candidates.size()!=1){result.notes<< (candidates.isEmpty()?"未找到规则指定的游戏配置；可继续手动填写":"发现多份配置，无法唯一确定当前来源；请手动确认");return result;}
    QFile file(candidates.first());
    if(!file.open(QIODevice::ReadOnly) || file.size()>MaximumBytes){result.notes<<"配置不可读或超过1MiB，未修改环境";return result;}
    const auto parsed=parseRule(file.read(MaximumBytes+1),selected);
    for(auto it=parsed.fields.begin();it!=parsed.fields.end();++it)result.fields[it.key()]=it.value();
    result.notes+=parsed.notes; result.details=parsed.details;result.files=candidates;
    if(!result.details.isEmpty() || !parsed.fields.isEmpty()) {
        result.details["识别规则"]=result.ruleId; result.details["规则库版本"]=result.ruleVersion;
    }
    result.watchPaths+=candidates; result.watchPaths.removeDuplicates();return result;
}
