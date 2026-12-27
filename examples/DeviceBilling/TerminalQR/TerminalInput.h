#pragma once

class TerminalInput {
public:
  enum Result { Pending, Ready, Rejected };

  Result push(char c) {
    if (c != '\n') {
      if (!c || length == sizeof(buffer) - 1)
        invalid = true;
      else if (!invalid)
        buffer[length++] = c;
      return Pending;
    }

    if (length && buffer[length - 1] == '\r')
      --length;
    buffer[length] = '\0';
    const Result result = invalid ? Rejected : Ready;
    length = 0;
    invalid = false;
    return result;
  }

  const char *text() const { return buffer; }

private:
  char buffer[33] = {};
  unsigned length = 0;
  bool invalid = false;
};
