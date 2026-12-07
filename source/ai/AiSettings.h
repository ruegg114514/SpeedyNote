#pragma once

// ============================================================================
// AiSettings - runtime-configurable AI provider configuration
// ============================================================================
// Mirrors the PalmRejectionSettings pattern: one header-only struct shared by
// the settings dialog (writer) and the chat client (reader), persisted under
// the QSettings group "ai". The client is OpenAI-compatible, so any provider
// exposing /chat/completions works (DeepSeek, OpenAI, Moonshot, OpenRouter,
// Ollama, LM Studio, ...).
// ============================================================================

#include <QSettings>
#include <QString>
#include <QtGlobal>

struct AiSettings {
    // ---- Provider --------------------------------------------------------
    QString baseUrl = QStringLiteral("https://api.deepseek.com/v1");
    QString model   = QStringLiteral("deepseek-chat");
    QString apiKey;
    QString systemPrompt = QStringLiteral(
        "你是 SpeedyNote 的笔记助手。用户会发来手写或页面的截图提问。"
        "回答要简洁、准确，使用 Markdown；数学公式用 LaTeX，行内写 $...$，"
        "独立公式写 $$...$$。");

    /// Used when a screenshot is sent without typed text.
    QString defaultShotPrompt = QStringLiteral(
        "请解释截图里圈出的内容，重点讲我不明白的地方。");

    // ---- Generation ------------------------------------------------------
    bool  stream        = true;
    int   maxTokens     = 1024;
    qreal temperature   = 0.3;
    int   timeoutMs     = 120000;

    // ---- Persistence -----------------------------------------------------
    static AiSettings& instance() {
        static AiSettings s;
        return s;
    }

    void load() {
        QSettings s(QStringLiteral("SpeedyNote"), QStringLiteral("App"));
        s.beginGroup(QStringLiteral("ai"));
        baseUrl           = s.value(QStringLiteral("baseUrl"), baseUrl).toString();
        model             = s.value(QStringLiteral("model"), model).toString();
        apiKey            = s.value(QStringLiteral("apiKey"), apiKey).toString();
        systemPrompt      = s.value(QStringLiteral("systemPrompt"), systemPrompt).toString();
        defaultShotPrompt = s.value(QStringLiteral("defaultShotPrompt"), defaultShotPrompt).toString();
        stream            = s.value(QStringLiteral("stream"), stream).toBool();
        maxTokens         = s.value(QStringLiteral("maxTokens"), maxTokens).toInt();
        temperature       = s.value(QStringLiteral("temperature"), temperature).toDouble();
        timeoutMs         = s.value(QStringLiteral("timeoutMs"), timeoutMs).toInt();
        s.endGroup();
        clamp();
    }

    void save() const {
        QSettings s(QStringLiteral("SpeedyNote"), QStringLiteral("App"));
        s.beginGroup(QStringLiteral("ai"));
        s.setValue(QStringLiteral("baseUrl"), baseUrl);
        s.setValue(QStringLiteral("model"), model);
        s.setValue(QStringLiteral("apiKey"), apiKey);
        s.setValue(QStringLiteral("systemPrompt"), systemPrompt);
        s.setValue(QStringLiteral("defaultShotPrompt"), defaultShotPrompt);
        s.setValue(QStringLiteral("stream"), stream);
        s.setValue(QStringLiteral("maxTokens"), maxTokens);
        s.setValue(QStringLiteral("temperature"), temperature);
        s.setValue(QStringLiteral("timeoutMs"), timeoutMs);
        s.endGroup();
    }

    void clamp() {
        maxTokens   = qBound(64, maxTokens, 8192);
        temperature = qBound(0.0, temperature, 2.0);
        timeoutMs   = qBound(5000, timeoutMs, 600000);
        if (baseUrl.trimmed().isEmpty())
            baseUrl = QStringLiteral("https://api.deepseek.com/v1");
    }

    /// True when the panel may attempt a request. The key is required here:
    /// an unconfigured panel shows a hint instead of firing a request that is
    /// guaranteed to 401.
    bool isConfigured() const {
        return !baseUrl.trimmed().isEmpty() && !model.trimmed().isEmpty()
            && !apiKey.trimmed().isEmpty();
    }
};

inline AiSettings& aiSettings() {
    return AiSettings::instance();
}
