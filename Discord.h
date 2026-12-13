// Conexão com o app do Discord pelo "named pipe" local do Windows.
#pragma once
#include <windows.h>
#include <string>
#include "Core.h"

class DiscordPipe
{
public:
    ~DiscordPipe() { close(); }

    bool isOpen() const { return pipe != INVALID_HANDLE_VALUE; }

    bool open (const std::string& handshakeJson)
    {
        close();

        for (int i = 0; i < 10 && ! isOpen(); ++i)
        {
            const auto name = L"\\\\.\\pipe\\discord-ipc-" + std::to_wstring (i);
            pipe = CreateFileW (name.c_str(), GENERIC_READ | GENERIC_WRITE,
                                0, nullptr, OPEN_EXISTING, 0, nullptr);
        }

        return isOpen() && send (0, handshakeJson);
    }

    bool send (uint32_t opcode, const std::string& json)
    {
        if (! isOpen())
            return false;

        const auto data = core::frame (opcode, json);
        DWORD written = 0;

        if (! WriteFile (pipe, data.data(), static_cast<DWORD> (data.size()), &written, nullptr)
            || written != data.size())
        {
            close();
            return false;
        }

        return true;
    }

    // Lê as respostas pendentes sem travar. Devolve a última mensagem de erro, se houver.
    std::string poll()
    {
        std::string error;

        while (isOpen())
        {
            DWORD available = 0;
            if (! PeekNamedPipe (pipe, nullptr, 0, nullptr, &available, nullptr))
            {
                close();
                break;
            }

            if (available < 8)
                break;

            uint32_t header[2] = {};
            if (! read (header, sizeof (header)) || header[1] > 65536)
            {
                close();
                break;
            }

            std::string body (header[1], '\0');
            if (header[1] > 0 && ! read (&body[0], header[1]))
            {
                close();
                break;
            }

            if (header[0] == 2)      // Discord fechou a conexão (ex.: ID inválido)
            {
                error = body;
                close();
            }
            else if (header[0] == 3) // ping -> pong
                send (4, body);
            else if (body.find ("\"evt\":\"ERROR\"") != std::string::npos)
                error = body;
        }

        return error;
    }

    void close()
    {
        if (isOpen())
            CloseHandle (pipe);

        pipe = INVALID_HANDLE_VALUE;
    }

private:
    bool read (void* destination, DWORD size)
    {
        auto* out = static_cast<char*> (destination);

        while (size > 0)
        {
            DWORD got = 0;
            if (! ReadFile (pipe, out, size, &got, nullptr) || got == 0)
                return false;

            out += got;
            size -= got;
        }

        return true;
    }

    HANDLE pipe = INVALID_HANDLE_VALUE;
};
