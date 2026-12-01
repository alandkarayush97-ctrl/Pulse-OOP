# Pulse (React frontend + C++ backend)

## Run backend (Windows)
Needs: CMake + MSVC C++ (Visual Studio Build Tools, "Desktop development with C++").
Open **x64 Native Tools Command Prompt for VS** (or "Developer PowerShell for VS"):

    cd backend-cpp
    build.bat
    build\Release\pulse_server.exe

Prints `API running on http://localhost:4000`.
Data is stored as NoSQL JSON documents in `backend-cpp/data_nosql/` (delete the directory or individual JSON files to reset).
Run the exe from inside `backend-cpp` so it finds `.env`.

To run the automated NoSQL test suite:
    build\Release\test_nosql.exe

## Run backend (Linux/Mac)
    cd backend-cpp && cmake -S . -B build && cmake --build build && ./build/pulse_server

## Run frontend
    npm install
    npm run dev

## OOP map (backend-cpp/src)
- Abstraction: `Controller`, `BaseRepository`, `Notification`, `IMiddleware`, `IPasswordHasher` (pure virtual)
- Inheritance: 4 repositories (`UserRepository`, `TweetRepository`, `NotificationRepository`, `MessageRepository`), 6 controllers, 5 notification types, 2 middlewares
- Polymorphism: `registerRoutes()`, `getMessage()`, `remove()` (TweetRepository overrides base cascade), `IPasswordHasher`
- Encapsulation: private members + getters in `Tweet`, thread-safe RAII `NoSqlDatabase` & `Collection` with disk persistence
- Factory: `NotificationFactory::create`
- Dependency injection: constructors in `main.cpp` (composition root)

## NoSQL Document Architecture (`data_nosql/`)
- `users.json`: Document store of users, credentials, profile, and embedded `followers`/`following` arrays.
- `tweets.json`: Document store of tweets with embedded `likes`, `retweets`, `reactions`, and `co_authors` subdocuments.
- `messages.json`: Direct messaging store.
- `notifications.json`: Activity and event notifications.
