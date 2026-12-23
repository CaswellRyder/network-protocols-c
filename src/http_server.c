#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <sans.h>

int http_server(const char *serverHost, int serverPort)
{
    char requestBuffer[1025] = {0}; // debug - test
    char requestMethod[8];
    char requestPath[1024];
    char responseBuffer[1024];
    struct stat fileInformation;
    FILE *requestedFile = NULL;
    long long fileLengthInBytes = 0;
    int responseStatusCode = 404;
    const char *responseStatusText = "Not Found";

    int clientSocketIdentifier = sans_accept(serverHost, serverPort, IPPROTO_TCP);
    if (clientSocketIdentifier < 0) {
        return -1;
    }

    // Receive the request and end it with a null char
    int requestBytesReceived = sans_recv_pkt(clientSocketIdentifier,
        requestBuffer, 1024);

    if (requestBytesReceived <= 0) {
        sans_disconnect(clientSocketIdentifier);
        return -1;
    }
    requestBuffer[requestBytesReceived] = '\0';

    if (sscanf(requestBuffer, "%7s %1023s", requestMethod, requestPath) != 2 ||
        strcmp(requestMethod, "GET") != 0 || requestPath[0] != '/') {
        sans_disconnect(clientSocketIdentifier);
        return -1;
    }

    // Skip the leading slash in requested path
    char *localFilePath = requestPath + 1;
    if (stat(localFilePath, &fileInformation) == 0) {
        requestedFile = fopen(localFilePath, "rb");
    }

    if (requestedFile != NULL) {
        responseStatusCode = 200;
        responseStatusText = "OK";
        fileLengthInBytes = (long long)fileInformation.st_size;
    }

    int bytesToSend = snprintf(responseBuffer, sizeof(responseBuffer),
        "HTTP/1.1 %d %s\r\n"
        "Content-Length: %lld\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "\r\n",
        responseStatusCode, responseStatusText, fileLengthInBytes);

    // Send the header first then read and send the file in chunks
    while (bytesToSend > 0) {
        int totalBytesSent = 0;

        while (totalBytesSent < bytesToSend) {
            int bytesSent = sans_send_pkt(clientSocketIdentifier,
                responseBuffer + totalBytesSent, bytesToSend - totalBytesSent);

            if (bytesSent <= 0) {
                if (requestedFile != NULL) {
                    fclose(requestedFile);
                }
                sans_disconnect(clientSocketIdentifier);
                return -1;
            }

            totalBytesSent += bytesSent;
        }

        if (requestedFile == NULL) {
            break;
        }

        bytesToSend = fread(responseBuffer, 1, sizeof(responseBuffer),
            requestedFile);
    }

    if (requestedFile != NULL) {
        fclose(requestedFile);
    }
    sans_disconnect(clientSocketIdentifier);
    return 0;
}
