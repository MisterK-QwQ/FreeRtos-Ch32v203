Import("env")

env.AppendUnique(
    CXXFLAGS=[
        "-std=c++17",
        "-fabi-version=0",
        "-fno-exceptions",
        "-fno-rtti",
        "-fno-threadsafe-statics",
    ]
)
