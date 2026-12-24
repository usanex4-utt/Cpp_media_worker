
pipeline {
    agent any

    environment {
        DOCKER_EXE = 'C:\\Users\\DELL\\AppData\\Local\\Programs\\DockerDesktop\\resources\\bin\\docker.exe'
    }

    options {
        timeout(time: 45, unit: 'MINUTES')
        buildDiscarder(logRotator(numToKeepStr: '5'))
        timestamps()
        disableConcurrentBuilds()
    }

    stages {

        stage('Checkout C++ Worker') {
            steps {
                checkout scm
                echo 'C++ repository checkout successful.'
            }
        }

        stage('Check Docker') {
            steps {
                bat '''
                    @echo off

                    if not exist "%DOCKER_EXE%" (
                        echo ERROR: Docker executable missing.
                        exit /b 1
                    )

                    "%DOCKER_EXE%" --version
                    if errorlevel 1 exit /b 1

                    "%DOCKER_EXE%" info
                    if errorlevel 1 exit /b 1

                    echo Docker is ready.
                '''
            }
        }

        stage('Validate CMake Project') {
            steps {
                bat '''
                    @echo off

                    if not exist CMakeLists.txt (
                        echo ERROR: CMakeLists.txt missing.
                        exit /b 1
                    )

                    echo CMakeLists.txt found.
                '''
            }
        }

        stage('Build C++ Worker') {
            steps {
                bat '''
                    @echo off

                    "%DOCKER_EXE%" run --rm ^
                        -v "%CD%:/workspace" ^
                        -w /workspace ^
                        ubuntu:24.04 ^
                        bash -lc "apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y build-essential cmake pkg-config libhiredis-dev libcurl4-openssl-dev libssl-dev nlohmann-json3-dev && cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --parallel 2"

                    if errorlevel 1 (
                        echo ERROR: C++ compilation failed.
                        exit /b 1
                    )

                    echo C++ compilation successful.
                '''
            }
        }

        stage('Verify Build') {
            steps {
                bat '''
                    @echo off

                    if not exist build (
                        echo ERROR: Build directory missing.
                        exit /b 1
                    )

                    echo Build directory verified.
                    dir build
                '''
            }
        }

        stage('Deploy C++ Worker to Render') {
            steps {
                withCredentials([
                    string(
                        credentialsId: 'render-cpp-hook',
                        variable: 'HOOK'
                    )
                ]) {
                    bat '''
                        @echo off

                        curl.exe --fail --silent --show-error ^
                            --max-time 30 ^
                            --request POST "%HOOK%"

                        if errorlevel 1 (
                            echo ERROR: Render deployment trigger failed.
                            exit /b 1
                        )

                        echo Render deployment trigger accepted.
                    '''
                }
            }
        }
    }

    post {
        success {
            echo 'UTANEXA CPP WORKER: BUILD SUCCESSFUL AND RENDER DEPLOYMENT TRIGGERED.'
        }

        failure {
            echo 'UTANEXA CPP WORKER: PIPELINE FAILED. Check Console Output.'
        }

        always {
            echo 'C++ pipeline execution completed.'
        }
    }
}
