#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "include/sans.h"

static int sendAll(int socketId, const char *buffer, int bufferLength)
{
    int totalBytesSent = 0;

    while (totalBytesSent < bufferLength) {
        int bytesSent = sans_send_pkt(socketId, buffer + totalBytesSent,
            bufferLength - totalBytesSent);

        if (bytesSent <= 0) {
            fprintf(stderr, "Could not send the SMTP message.\n");
            return -1;
        }
        totalBytesSent += bytesSent;
    }
    return 0;
}

static int receiveResponse(int socketId, const char *expectedCode)
{
    char responseBuffer[1025];
    int bytesReceived = sans_recv_pkt(socketId, responseBuffer, 1024);

    if (bytesReceived <= 0) {
        fprintf(stderr, "Could not receive the SMTP response.\n");
        return -1;
    }

    responseBuffer[bytesReceived] = '\0';
    printf("%s", responseBuffer);
    if (responseBuffer[bytesReceived - 1] != '\n') {
        printf("\n");
    }

    if (bytesReceived < 3 || strncmp(responseBuffer, expectedCode, 3) != 0) {
        fprintf(stderr, "Expected SMTP response %s.\n", expectedCode);
        return -1;
    }
    return 0;
}

static int sendCommand(int socketId, const char *commandBuffer,
    int commandLength, const char *expectedCode)
{
    if (commandLength < 0 || commandLength >= 1024) {
        fprintf(stderr, "The SMTP command is too long.\n");
        return -1;
    }
    if (sendAll(socketId, commandBuffer, commandLength) < 0) {
        return -1;
    }
    return receiveResponse(socketId, expectedCode);
}

static int sendEmailFile(int socketId, FILE *emailFile,
    long long fileBytesRemaining)
{
    char fileBuffer[1024];
    char sendBuffer[1024];
    int sendLength = 0;
    int atLineStart = 1;
    int previousWasCarriageReturn = 0;
    int pendingDot = 0;
    int pendingDotLine = 0;

    while (fileBytesRemaining > 0) {
        int readLength = sizeof(fileBuffer);
        if (fileBytesRemaining < readLength) {
            readLength = (int)fileBytesRemaining;
        }

        int bytesRead = fread(fileBuffer, 1, readLength, emailFile);
        if (bytesRead <= 0) {
            fprintf(stderr, "Could not read the complete email file.\n");
            return -1;
        }
        fileBytesRemaining -= bytesRead;

        for (int byteIndex = 0; byteIndex < bytesRead; byteIndex++) {
            char currentCharacter = fileBuffer[byteIndex];

            // Leave room for extra dots and line endings
            if (sendLength > (int)sizeof(sendBuffer) - 8) {
                if (sendAll(socketId, sendBuffer, sendLength) < 0) {
                    return -1;
                }
                sendLength = 0;
            }

            if (currentCharacter == '\n' && previousWasCarriageReturn) {
                previousWasCarriageReturn = 0;
                continue;
            }
            previousWasCarriageReturn = (currentCharacter == '\r');

            // More text after dot line keep it in body
            if (pendingDotLine) {
                sendBuffer[sendLength++] = '.';
                sendBuffer[sendLength++] = '.';
                sendBuffer[sendLength++] = '\r';
                sendBuffer[sendLength++] = '\n';
                pendingDotLine = 0;
            }

            if (pendingDot) {
                pendingDot = 0;
                if (currentCharacter == '\r' || currentCharacter == '\n') {
                    pendingDotLine = 1;
                    continue;
                }

                // Extra dot at start of line
                sendBuffer[sendLength++] = '.';
                sendBuffer[sendLength++] = '.';
                atLineStart = 0;
            }

            if (atLineStart && currentCharacter == '.') {
                pendingDot = 1;
            } else if (currentCharacter == '\r' || currentCharacter == '\n') {
                sendBuffer[sendLength++] = '\r';
                sendBuffer[sendLength++] = '\n';
                atLineStart = 1;
            } else {
                sendBuffer[sendLength++] = currentCharacter;
                atLineStart = 0;
            }
        }
    }

    if (sendLength > (int)sizeof(sendBuffer) - 8) {
        if (sendAll(socketId, sendBuffer, sendLength) < 0) {
            return -1;
        }
        sendLength = 0;
    }

    if (pendingDot) {
        sendBuffer[sendLength++] = '.';
        sendBuffer[sendLength++] = '.';
        atLineStart = 0;
    }

    if (!atLineStart) {
        sendBuffer[sendLength++] = '\r';
        sendBuffer[sendLength++] = '\n';
    }

    // One dot line to end message
    sendBuffer[sendLength++] = '.';
    sendBuffer[sendLength++] = '\r';
    sendBuffer[sendLength++] = '\n';
    return sendAll(socketId, sendBuffer, sendLength);
}

static int runSmtpExchange(int socketId, const char *emailAddress,
    FILE *emailFile, long long fileLength)
{
    char commandBuffer[1024];
    int commandLength;

    if (receiveResponse(socketId, "220") < 0) {
        return -1;
    }

    commandLength = snprintf(commandBuffer, sizeof(commandBuffer),
        "HELO localhost\r\n");
    if (sendCommand(socketId, commandBuffer, commandLength, "250") < 0) {
        return -1;
    }

    commandLength = snprintf(commandBuffer, sizeof(commandBuffer),
        "MAIL FROM: <%s>\r\n", emailAddress);
    if (sendCommand(socketId, commandBuffer, commandLength, "250") < 0) {
        return -1;
    }

    commandLength = snprintf(commandBuffer, sizeof(commandBuffer),
        "RCPT TO: <%s>\r\n", emailAddress);
    if (sendCommand(socketId, commandBuffer, commandLength, "250") < 0) {
        return -1;
    }

    if (sendCommand(socketId, "DATA\r\n", 6, "354") < 0) {
        return -1;
    }

    if (sendEmailFile(socketId, emailFile, fileLength) < 0 ||
        receiveResponse(socketId, "250") < 0) {
        return -1;
    }

    return sendCommand(socketId, "QUIT\r\n", 6, "221");
}

int smtp_agent(const char* host, int port) {
    char emailAddress[256];
    char filePath[1024];
    struct stat fileInformation;

    if (scanf("%255s %1023s", emailAddress, filePath) != 2) {
        fprintf(stderr, "Enter your email address and the email file path.\n");
        return -1;
    }

    if (stat(filePath, &fileInformation) != 0 ||
        !S_ISREG(fileInformation.st_mode) || fileInformation.st_size < 0) {
        fprintf(stderr, "Could not find a regular file at %s.\n", filePath);
        return -1;
    }

    FILE *emailFile = fopen(filePath, "rb");
    if (emailFile == NULL) {
        fprintf(stderr, "Could not open %s.\n", filePath);
        return -1;
    }

    int socketId = sans_connect(host, port, IPPROTO_TCP);
    if (socketId < 0) {
        fprintf(stderr, "Could not connect to the SMTP server.\n");
        fclose(emailFile);
        return -1;
    }

    int result = runSmtpExchange(socketId, emailAddress, emailFile,
        (long long)fileInformation.st_size);

    if (fclose(emailFile) != 0) {
        result = -1;
    }
    if (sans_disconnect(socketId) != 0) {
        result = -1;
    }
    return result;
}
