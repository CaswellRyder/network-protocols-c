#include <netinet/in.h>
#include "include/sans.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int http_client(const char* host, int port) {
  char method[16], path[512], buffer[1024], headerLine[1024];
  int headerPos = 0, readingHeaders = 1;
  long contentLength = -1, bodyBytes = 0;

  fprintf(stderr, "Enter GET and a path without the leading /: ");
  if (scanf("%15s %511s", method, path) != 2 ||
      strcmp(method, "GET") != 0 || path[0] == '/')
    return -1;

  int requestLength = snprintf(buffer, sizeof(buffer),
      "%s /%s HTTP/1.1\r\n"
      "Host: %s:%d\r\n"
      "User-Agent: sans/1.0\r\n"
      "Cache-Control: no-cache\r\n"
      "Connection: close\r\n"
      "Accept: */*\r\n\r\n", method, path, host, port);

  if (requestLength < 0 || requestLength >= (int)sizeof(buffer))
      return -1;

  int socketId = sans_connect(host, port, IPPROTO_TCP);
  if (socketId < 0)
      return -1;

  for (int bytesSent = 0; bytesSent < requestLength;) {
      int sentCount = sans_send_pkt(socketId, buffer + bytesSent, requestLength - bytesSent);

      if (sentCount <= 0) {
          sans_disconnect(socketId);
          return -1;
      }
      bytesSent += sentCount;
  }

  while (readingHeaders || contentLength < 0 || bodyBytes < contentLength) {
      int readLimit = sizeof(buffer);
      if (!readingHeaders && contentLength >= 0 && contentLength - bodyBytes < readLimit)
          readLimit = (int)(contentLength - bodyBytes);

      int recvCount = sans_recv_pkt(socketId, buffer, readLimit);
      if (recvCount <= 0)
          break;

      for (int byteIndex = 0; byteIndex < recvCount; byteIndex++) {
          char currentChar = buffer[byteIndex];
          printf("%c", currentChar);

          if (!readingHeaders) {
              bodyBytes++;
          } else if (currentChar == '\n') {
              headerLine[headerPos] = '\0';
              if (strcmp(headerLine, "\r") == 0)
                  readingHeaders = 0;
              else if (strncmp(headerLine, "content-length:", 15) == 0)
                  contentLength = strtol(headerLine + 15, NULL, 10);
              headerPos = 0;
          } else if (headerPos < (int)sizeof(headerLine) - 1) {
              if (currentChar >= 'A' && currentChar <= 'Z')
                  currentChar += 'a' - 'A';
              headerLine[headerPos++] = currentChar;
          }
      }
  }

  sans_disconnect(socketId);
      return 0;
}
