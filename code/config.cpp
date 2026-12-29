#include "config.h"
#include <iostream>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include "include/rapidjson/document.h"
#include "include/rapidjson/writer.h"
#include "include/rapidjson/rapidjson.h"
#include "include/rapidjson/filereadstream.h"
#include "include/rapidjson/filewritestream.h"

void Config::Load()
{
    FILE* fp = fopen(_FilePath,"r");
    if (fp == NULL)
        return;
    char buffer[65536];
    rapidjson::FileReadStream inputStream(fp,buffer, sizeof(buffer));
    Settings.ParseStream(inputStream);
    fclose(fp);

    // Loaded only if what was read is a configuration: a file that does not
    // parse, or parses to something other than an object, has no settings in
    // it, and every lookup below is a lookup in an object. The caller reports
    // a configuration that did not load and stops.
    loaded = !Settings.HasParseError() && Settings.IsObject();
}

// A setting the game cannot start without is missing or is the wrong kind of
// thing. This is a mistake in the file and not something to carry on from, so
// it stops the game, as it always did; what it did not do was say which
// setting. The logger is not up when the configuration is read, so this goes
// to the console, the way the "could not load configuration" message does.
[[noreturn]] void Config::Fail(const char* key, const char* problem)
{
    fprintf(stderr, "FATAL: configuration '%s': %s '%s'\n", _FilePath, problem, key);
    exit(1);
}

std::string Config::GetValue(const char* key)
{
    if (!Settings.IsObject() || !Settings.HasMember(key))
        Fail(key, "no setting named");

    if(Settings[key].IsString())
    {
        return Settings[key].GetString();
    }
    else if (Settings[key].IsInt64())
    {
        return std::to_string(Settings[key].GetInt64());
    }

    Fail(key, "neither text nor a whole number in");
}

// A setting that has to be a number: a whole number, or text that is all of
// one, which is how some of these have been written in configuration files.
// Anything else stopped the game from inside the conversion, with nothing to
// say which setting it was.
long Config::GetNumber(const char* key)
{
    const std::string text = GetValue(key);
    char* end = nullptr;

    errno = 0;
    const long number = strtol(text.c_str(), &end, 10);

    if (text.empty() || end == text.c_str() || *end != '\0' || errno != 0)
        Fail(key, "not a whole number in");

    return number;
}


DbConnection Config::GetDbConnection(const char* connection)
{
    if (!Settings.IsObject()
        || !Settings.HasMember("DbConnections")
        || !Settings["DbConnections"].IsObject()
        || !Settings["DbConnections"].HasMember(connection)
        || !Settings["DbConnections"][connection].IsObject())
    {
        Fail(connection, "no database connection named");
    }

    for (const char* field : {"Db", "Host", "Pwd", "User"})
    {
        if (!Settings["DbConnections"][connection].HasMember(field)
            || !Settings["DbConnections"][connection][field].IsString())
        {
            Fail(field, "a database connection is missing its");
        }
    }

    auto conn = Settings["DbConnections"][connection].GetObject();
    DbConnection result = DbConnection();
    result.Db = std::string(conn["Db"].GetString());
    result.Host = std::string(conn["Host"].GetString());
    result.Pwd = std::string(conn["Pwd"].GetString());
    result.User = std::string(conn["User"].GetString());
    if(conn.HasMember("Port"))
    {
        if (!conn["Port"].IsUint())
            Fail("Port", "a database connection has something other than a port number as its");

        result.Port = conn["Port"].GetUint();
    }
    return result;   
}

Config::Config(const char* file)
{
    _FilePath = file;
    loaded = false;
    Load();
}

bool Config::isLoaded()
{
    return loaded;
}
