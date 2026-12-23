#pragma once

#include "platform/token_store.h"

#include <QMutex>
#include <memory>
#include <optional>

// A password store for tests. Several stores can share one memory, like copies of the app do.
class MemoryStore : public TokenStore
{
public:
    struct Memory {
        QMutex mutex;
        std::optional<QByteArray> secret;
        // Answers with these instead of working.
        std::optional<Status> readProblem;
        std::optional<Status> saveProblem;
        std::optional<Status> removeProblem;

        std::optional<QByteArray> now()
        {
            const QMutexLocker lock(&mutex);
            return secret;
        }
    };

    explicit MemoryStore(std::shared_ptr<Memory> memory) : m_memory(std::move(memory)) {}

    Reading read() override
    {
        const QMutexLocker lock(&m_memory->mutex);
        if (m_memory->readProblem)
            return {*m_memory->readProblem};
        if (!m_memory->secret)
            return {Status::Missing};
        return {Status::Done, *m_memory->secret};
    }
    Status save(const QByteArray& secret) override
    {
        const QMutexLocker lock(&m_memory->mutex);
        if (m_memory->saveProblem)
            return *m_memory->saveProblem;
        m_memory->secret = secret;
        return Status::Done;
    }
    Status remove() override
    {
        const QMutexLocker lock(&m_memory->mutex);
        if (m_memory->removeProblem)
            return *m_memory->removeProblem;
        m_memory->secret.reset();
        return Status::Done;
    }

private:
    std::shared_ptr<Memory> m_memory;
};
