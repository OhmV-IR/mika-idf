// Runs the same checks as the workflows in .github/workflows, all of them through tools/ci/ci.sh. It installs no tools:
// the agent image has to have them.

// The workspace stays between builds, so start empty, as GitHub does
def checkoutFresh() {
	deleteDir()
	checkout scm
}

def check(String name) {
	checkoutFresh()
	sh "bash tools/ci/ci.sh ${name}"
}

// For the checks that need ESP-IDF. Keep this version in step with the workflows.
def idfCheck(String name) {
	checkoutFresh()
	sh "eim run \"bash tools/ci/ci.sh ${name}\" v5.5.6"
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
					steps {
						idfCheck("firmware")
						archiveArtifacts artifacts: 'build/*.bin, build/*.map', fingerprint: true
					}
				}
				stage("Build Bluetooth chip firmware") {
					agent { label 'linux && x64' }
					steps {
						idfCheck("bluetooth-firmware")
						archiveArtifacts artifacts: 'bluetooth/build/*.bin, bluetooth/build/*.map', fingerprint: true
					}
				}
				stage("Build with development options") {
					agent { label 'linux && x64' }
					steps {
						idfCheck("test-firmware")
					}
				}
				stage("Build with every feature left out") {
					agent { label 'linux && x64' }
					steps {
						idfCheck("minimal-firmware")
					}
				}
				stage("clang-tidy") {
					agent { label 'linux && x64' }
					steps {
						idfCheck("clang-tidy")
					}
				}
				stage("cppcheck") {
					agent { label 'linux && x64' }
					steps {
						check("cppcheck")
					}
				}
				stage("PC tests") {
					agent { label 'linux && x64' }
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
					steps {
						check("fonts")
					}
				}
			}
		}
	}
}
