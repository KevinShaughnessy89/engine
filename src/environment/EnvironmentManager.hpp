#pragma once

class EnvironmentManager {
   public:
    EnvironmentManager();
    ~EnvironmentManager();
    void init();
    void update(double deltaTime);
};