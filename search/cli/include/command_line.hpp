#ifndef SEARCH_CLI_INCLUDE_COMMAND_LINE_HPP_
#define SEARCH_CLI_INCLUDE_COMMAND_LINE_HPP_

namespace cli {

class CommandLine {
   public:
    static int Run(int argc, char** argv);

   private:
    static int Index(int argc, char** argv);
    static int Search(int argc, char** argv);
    static int Study(int argc, char** argv);
    static int Tokenize(int argc, char** argv);
    static int Zipf(int argc, char** argv);
    static int Compression(int argc, char** argv);
    static int Jumps(int argc, char** argv);
};

}  // namespace cli

#endif  // SEARCH_CLI_INCLUDE_COMMAND_LINE_HPP_
