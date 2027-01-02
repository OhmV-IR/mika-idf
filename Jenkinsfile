// Runs the same checks as the workflows in .github/workflows, all of them through tools/ci/ci.sh. Jenkins installs
// the tools that a stage names in its "tools" when the agent doesn't have them yet. Their versions are in the settings of
// Jenkins, under Tools. Keep the one of ESP-IDF in step with the workflows. The compilers and Python are in the agent image.

// The workspace stays between builds, so start empty, as GitHub does
def checkoutFresh() {
	deleteDir()
	checkout scm
}

def check(String name) {
	checkoutFresh()
	sh "bash tools/ci/ci.sh ${name}"
}

pipeline {
	agent none
	options {
		skipDefaultCheckout()
	}
	stages {
		stage("Checks") {
			parallel {
				stage("Build firmware") {
					agent { label 'linux && x64' }
					tools {
						espIdf 'idf-5.5.6'
					}
					steps {
						check("firmware")
						archiveArtifacts artifacts: 'build/*.bin, build/*.map', fingerprint: true
					}
				}
				stage("Build Bluetooth chip firmware") {
					agent { label 'linux && x64' }
					tools {
						espIdf 'idf-5.5.6'
					}
					steps {
						check("bluetooth-firmware")
						archiveArtifacts artifacts: 'bluetooth/build/*.bin, bluetooth/build/*.map', fingerprint: true
					}
				}
				stage("Build with development options") {
					agent { label 'linux && x64' }
					tools {
						espIdf 'idf-5.5.6'
					}
					steps {
						check("test-firmware")
					}
				}
				stage("Build with every feature left out") {
					agent { label 'linux && x64' }
					tools {
						espIdf 'idf-5.5.6'
					}
					steps {
						check("minimal-firmware")
					}
				}
				stage("clang-tidy") {
					agent { label 'linux && x64' }
					tools {
						espIdf 'idf-5.5.6'
					}
					steps {
						check("clang-tidy")
					}
				}
				stage("cppcheck") {
					agent { label 'linux && x64' }
					tools {
						pythonTools 'cppcheck-1.5.3'
					}
					environment {
						CPPCHECK = 'cppcheck'
					}
					steps {
						check("cppcheck")
					}
				}
				stage("PC tests") {
					agent { label 'linux && x64' }
					tools {
						cmake 'cmake-4'
					}
					steps {
						check("unit-tests")
					}
					post {
						always {
							junit testResults: 'tests/build/junit.xml', allowEmptyResults: true
						}
					}
				}
				stage("UI check") {
					agent { label 'linux && x64' }
					tools {
						cmake 'cmake-4'
						releaseAsset 'ninja-1'
					}
					steps {
						check("ui-check")
					}
					post {
						failure {
							archiveArtifacts artifacts: 'tools/ui_check/out/**', allowEmptyArchive: true
						}
					}
				}
				stage("Bench tool self-test") {
					agent { label 'linux && x64' }
					steps {
						check("bench-selftest")
					}
				}
				stage("Generated fonts") {
					agent { label 'linux && x64' }
					tools {
						nodejs 'node24'
					}
					steps {
						check("fonts")
					}
				}
			}
		}
	}
}
