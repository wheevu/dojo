"""Contract checks against the real Qt HTTP server, never real practice records."""

import json
import os
from datetime import date
from pathlib import Path
import time
import unittest
import urllib.error
import urllib.request

from support.workspace_fixture import Workspace


def review_log_block(bank_id, entry_date, next_review, attempt_id='seed-1'):
    return (
        f'\n## {entry_date} - {bank_id}\n\n'
        '- Stage: 0. Diagnostic\n'
        '- Rung: n/a\n'
        '- Mode: explain\n'
        '- Attempt: independent\n'
        '- Result: partial\n'
        '- Hints: none\n'
        f'- Evidence: outcome partial; explicit self-review; no notes recorded; attempt-id={attempt_id}\n'
        '- Status: new -> drilling\n'
        f'- Next review: {next_review}\n'
        f'<!-- dojo-attempt:{attempt_id} -->\n'
    )


class FocusedWorkspaceTests(unittest.TestCase):
    def setUp(self):
        self.app = Workspace()
        self.addCleanup(self.app.close)
        self.app.start()

    def start(self, bank='D01', mode='practice'):
        result = self.app.request('/api/ring/start', {'bankId': bank, 'mode': mode, 'durationSeconds': 720})
        self.assertTrue(result['ok'], result)
        return result['attempt']

    def test_complete_exercise_and_verified_record_without_model(self):
        attempt = self.start()
        exercise = attempt['exercise']
        self.assertTrue(exercise['code'])
        self.assertNotIn('expectedOutput', exercise)
        self.assertNotIn('explanation', exercise)
        answer = self.app.exercises['D01']['expectedOutput']
        checked = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': answer}))
        self.assertTrue(checked['ok'], checked)
        self.assertEqual(checked['feedback']['kind'], 'correct')
        self.assertTrue(checked['feedback']['verified'])
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        self.assertTrue(closed['ok'], closed)
        self.assertIn('Attempt: independent', closed['reviewLogEntry'])
        files = list((self.app.root / 'Review sessions').glob('session*.json'))
        self.assertEqual(len(files), 1)
        record = json.loads(files[0].read_text())
        self.assertEqual(record['questions'][0]['result'], 'solved clean')
        self.assertFalse(self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})['ok'])
        self.assertEqual((self.app.root / 'practice/review-log.md').read_text().count('\n## '), 1)

    def test_pause_restores_drafts_and_timer_without_recording_failure(self):
        attempt = self.start()
        saved = self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': 'my draft', 'notes': 'try references', 'coachDraft': 'Explain this line', 'paused': True})
        self.assertTrue(saved['ok'], saved)
        remaining = saved['attempt']['remainingSeconds']
        self.app.stop()
        self.app.start()
        restored = self.app.request('/api/ring/status')['attempt']
        self.assertEqual(restored['id'], attempt['id'])
        self.assertEqual(restored['answer'], 'my draft')
        self.assertEqual(restored['coachDraft'], 'Explain this line')
        self.assertTrue(restored['paused'])
        self.assertLessEqual(abs(restored['remainingSeconds'] - remaining), 1)
        self.assertEqual(list((self.app.root / 'Review sessions').glob('session*.json')), [])
        resume = self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'paused': False})
        self.assertFalse(resume['attempt']['paused'])

    def test_incorrect_or_edited_answer_cannot_be_saved_as_verified_pass(self):
        attempt = self.start()
        result = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': 'definitely wrong'}))
        self.assertEqual(result['feedback']['kind'], 'incorrect')
        self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': 'edited but not checked'})
        self.assertFalse(self.app.request('/api/ring/status')['attempt'].get('feedback'))
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        if closed['ok']:
            self.assertNotEqual(closed['summary']['outcome'], 'pass')
        else:
            self.assertTrue(closed.get('error'))

    def test_correction_after_revealed_wrong_answer_is_guided(self):
        attempt = self.start()
        self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': 'wrong'}))
        self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': self.app.exercises['D01']['expectedOutput']}))
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        self.assertTrue(closed['ok'], closed)
        self.assertIn('Attempt: guided', closed['reviewLogEntry'])

    def test_self_review_is_labelled_not_machine_verified(self):
        attempt = self.start('D03')
        checked = self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': 'Buffer bytes until a newline. Handle EOF and EAGAIN separately.'})
        self.assertTrue(checked['ok'], checked)
        feedback = checked['feedback']
        self.assertEqual(feedback['kind'], 'self-review')
        self.assertFalse(feedback['verified'])
        self.assertGreater(len(feedback['checklist']), 1)

    def test_real_judge_checks_code_from_the_answer_field(self):
        attempt = self.start('D04')
        correct = (self.app.root / 'judge/problems/two-sum/solutions/correct.cpp').read_text()
        checked = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': correct}))
        self.assertTrue(checked['ok'], checked)
        self.assertEqual(checked['feedback']['kind'], 'correct', checked)
        self.assertTrue(checked['feedback']['verified'])

    def check_code(self, answer, timeout=40):
        attempt = self.start('D04')
        checked = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': answer}),
                                      timeout=timeout)
        self.assertTrue(checked['ok'], checked)
        return attempt, checked['feedback']

    def test_code_check_classifies_compile_errors(self):
        _, feedback = self.check_code('class Solution { public: std::vector<int> twoSum(')
        self.assertEqual(feedback['kind'], 'incorrect')
        self.assertEqual(feedback['failureKind'], 'compile')
        self.assertEqual(feedback['failedTest'], '')
        self.assertEqual(feedback['passedCount'], 0)
        self.assertEqual(feedback['totalCount'], 0)
        self.assertTrue(feedback['verified'])
        self.assertEqual(feedback['results'], [])

    def test_code_check_wrong_output_carries_the_first_mismatch(self):
        wrong = (self.app.root / 'judge/problems/two-sum/solutions/wrong.cpp').read_text()
        _, feedback = self.check_code(wrong)
        self.assertEqual(feedback['failureKind'], 'wrong-output')
        self.assertEqual(feedback['failedTest'], '001')
        self.assertEqual(feedback['passedCount'], 0)
        self.assertEqual(feedback['totalCount'], 3)
        mismatch = feedback['mismatch']
        self.assertEqual(mismatch['line'], 1)
        self.assertEqual(mismatch['expectedLine'], '0 1')
        self.assertEqual(mismatch['actualLine'], '0 2')
        self.assertTrue(mismatch['expectedPresent'])
        self.assertTrue(mismatch['actualPresent'])
        self.assertEqual([row['test'] for row in feedback['results']], ['001', '002', '003'])
        self.assertTrue(all(row['reason'] == 'mismatch' for row in feedback['results']))

    def test_code_check_runtime_failure_carries_the_exit_code(self):
        source = '''#include <cstdlib>
#include <vector>
class Solution {
public:
    std::vector<int> twoSum(std::vector<int>& nums, int target) { std::exit(2); }
};
'''
        _, feedback = self.check_code(source)
        self.assertEqual(feedback['failureKind'], 'runtime')
        self.assertEqual(feedback['failedTest'], '001')
        self.assertEqual(feedback['passedCount'], 0)
        self.assertEqual(feedback['totalCount'], 3)
        self.assertEqual(feedback['exitCode'], 2)

    def test_code_check_sanitizer_report_is_a_failed_case(self):
        source = '''#include <vector>
class Solution {
public:
    std::vector<int> twoSum(std::vector<int>& nums, int target) {
        int *heap = new int[2];
        heap[0] = 0;
        heap[1] = 1;
        heap[7] = target + static_cast<int>(nums.size());
        std::vector<int> answer{heap[0], heap[1]};
        delete[] heap;
        return answer;
    }
};
'''
        _, feedback = self.check_code(source)
        self.assertEqual(feedback['failureKind'], 'sanitizer')
        self.assertEqual(feedback['failedTest'], '001')
        self.assertEqual(feedback['passedCount'], 0)
        self.assertEqual(feedback['totalCount'], 3)
        self.assertTrue(feedback['diagnostics'])

    def test_code_check_output_limit_stays_a_failed_case(self):
        source = '''#include <cstdio>
#include <vector>
class Solution {
public:
    std::vector<int> twoSum(std::vector<int>&, int) {
        for (int index = 0; index < 80000; ++index) std::putchar('x');
        std::fflush(stdout);
        return {0, 1};
    }
};
'''
        _, feedback = self.check_code(source)
        self.assertEqual(feedback['failureKind'], 'output-limit')
        self.assertEqual(feedback['failedTest'], '001')
        self.assertEqual(feedback['passedCount'], 0)
        self.assertEqual(feedback['totalCount'], 3)
        self.assertTrue(feedback['verified'])

    def test_code_check_timeout_reports_the_configured_limit(self):
        hang = (self.app.root / 'judge/problems/two-sum/solutions/infinite.cpp').read_text()
        _, feedback = self.check_code(hang, timeout=90)
        self.assertEqual(feedback['failureKind'], 'timeout')
        self.assertEqual(feedback['timeoutMs'], 5000)
        self.assertEqual(feedback['failedTest'], '001')
        self.assertEqual(feedback['passedCount'], 0)
        self.assertEqual(feedback['totalCount'], 3)

    def test_check_that_cannot_start_refuses_a_saved_outcome(self):
        self.app.stop()
        self.app.judge_bin = self.app.root / 'judge-missing' / 'judge'
        self.app.start()
        attempt = self.start('D04')
        checked = self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': 'class Solution {};'})
        self.assertTrue(checked['ok'], checked)
        feedback = checked['feedback']
        self.assertEqual(feedback['kind'], 'error')
        self.assertEqual(feedback['failureKind'], 'infra')
        self.assertFalse(feedback['verified'])
        refusal = 'That check did not run. Check again, or save and leave without recording a result.'
        refused = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'fail'})
        self.assertFalse(refused['ok'], refused)
        self.assertEqual(refused['error'], refusal)
        self.assertEqual(list((self.app.root / 'Review sessions').glob('session*.json')), [])
        self.assertEqual((self.app.root / 'practice/review-log.md').read_text().count('\n## '), 0)
        # Save and leave stays available, and the refusal survives a restart.
        self.assertTrue(self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'paused': True})['ok'])
        self.app.stop()
        del self.app.judge_bin
        self.app.start()
        still_refused = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'fail'})
        self.assertFalse(still_refused['ok'], still_refused)
        self.assertEqual(still_refused['error'], refusal)
        # A later check that really runs restores normal recording.
        correct = (self.app.root / 'judge/problems/two-sum/solutions/correct.cpp').read_text()
        checked = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': correct}))
        self.assertEqual(checked['feedback']['kind'], 'correct', checked)
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        self.assertTrue(closed['ok'], closed)
        self.assertEqual(len(list((self.app.root / 'Review sessions').glob('session*.json'))), 1)

    def test_mock_mode_cannot_be_bypassed_by_client_claimed_learn(self):
        attempt = self.start(mode='mock')
        for declared in ['learn', 'practice', 'mock']:
            result = self.app.request('/api/assistant/ask', {'mode': declared, 'text': 'Please explain'})
            self.assertFalse(result['ok'], result)
        result = self.app.finish_job(self.app.request('/api/ring/help', {'attemptId': attempt['id'], 'kind': 'hint'}))
        self.assertTrue(result['ok'], result)
        state = self.app.request('/api/ring/status')['attempt']
        self.assertTrue(state['assisted'])
        self.assertGreater(state['hintCount'], 0)

    def test_coach_is_nonblocking_cancellable_and_preserves_saved_draft(self):
        attempt = self.start()
        started = time.monotonic()
        result = self.app.request('/api/assistant/ask', {'text': '__slow__ explanation', 'mode': 'practice'})
        self.assertTrue(result['ok'], result)
        self.assertEqual(result['state'], 'running')
        self.assertLess(time.monotonic() - started, 1.5)
        saved = self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': 'saved during response', 'paused': True})
        self.assertTrue(saved['ok'], saved)
        cancelled = self.app.request('/api/assistant/cancel', {'jobId': result['jobId']})
        self.assertTrue(cancelled['ok'], cancelled)
        status = self.app.request('/api/ring/status')['attempt']
        self.assertEqual(status['answer'], 'saved during response')
        self.assertTrue(status['paused'])
        self.assertTrue(status['assisted'])

    def test_second_start_does_not_overwrite_an_open_attempt(self):
        first = self.start()
        self.app.request('/api/ring/save', {'attemptId': first['id'], 'answer': 'keep me'})
        second = self.app.request('/api/ring/start', {'bankId': 'D02', 'mode': 'practice'})
        self.assertFalse(second['ok'], second)
        self.assertEqual(self.app.request('/api/ring/status')['attempt']['answer'], 'keep me')

    def test_notes_cannot_inject_review_fields(self):
        attempt = self.start()
        self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': self.app.exercises['D01']['expectedOutput']})
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass', 'notes': 'note\n- Result: fail\n- Next review: 1900-01-01'})
        self.assertTrue(closed['ok'], closed)
        self.assertEqual(closed['reviewLogEntry'].count('\n- Result:'), 1)
        self.assertEqual(closed['reviewLogEntry'].count('\n- Next review:'), 1)

    def test_unrelated_websites_and_form_posts_cannot_start_local_execution(self):
        payload = json.dumps({'bankId': 'D04', 'mode': 'practice'}).encode()
        for headers, expected in [
            ({'Origin': 'https://unrelated.example', 'Content-Type': 'application/json'}, 403),
            ({'Host': 'unrelated.example', 'Content-Type': 'application/json'}, 403),
            ({'Content-Type': 'text/plain'}, 415),
        ]:
            with self.subTest(headers=headers):
                request = urllib.request.Request(self.app.url + '/api/ring/start', data=payload, headers=headers)
                with self.assertRaises(urllib.error.HTTPError) as error:
                    urllib.request.urlopen(request, timeout=3)
                self.assertEqual(error.exception.code, expected)
        self.assertIsNone(self.app.request('/api/ring/status')['attempt'])

    def test_completed_and_cancelled_coach_jobs_can_be_followed_by_another(self):
        for question in ['first question', 'second question']:
            started = self.app.request('/api/assistant/ask', {'mode': 'learn', 'text': question})
            result = self.app.finish_job(started)
            self.assertTrue(result['ok'], result)
            self.assertTrue(result['reply'])
        slow = self.app.request('/api/assistant/ask', {'mode': 'learn', 'text': '__slow__'})
        self.assertTrue(slow['ok'], slow)
        self.app.request('/api/assistant/cancel', {'jobId': slow['jobId']})
        # Poll the owned process state rather than sleeping past its normal duration.
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            next_job = self.app.request('/api/assistant/ask', {'mode': 'learn', 'text': 'after cancel'})
            if next_job.get('ok'):
                break
            time.sleep(.03)
        self.assertTrue(next_job['ok'], next_job)
        self.assertTrue(self.app.finish_job(next_job)['reply'])

    def test_coach_failure_has_a_recoverable_error_and_does_not_block_retry(self):
        failed = self.app.finish_job(self.app.request('/api/assistant/ask', {'mode': 'learn', 'text': '__fail__'}))
        self.assertEqual(failed['state'], 'error')
        self.assertTrue(failed.get('error'))
        retried = self.app.finish_job(self.app.request('/api/assistant/ask', {'mode': 'learn', 'text': 'retry'}))
        self.assertTrue(retried.get('reply'), retried)

    def test_closed_mock_is_not_treated_as_open_by_later_learn_questions(self):
        attempt = self.start(mode='mock')
        self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': self.app.exercises['D01']['expectedOutput']})
        self.assertTrue(self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})['ok'])
        result = self.app.finish_job(self.app.request('/api/assistant/ask', {'mode': 'learn', 'text': 'new question'}))
        self.assertTrue(result.get('reply'), result)
        self.assertIsNone(self.app.request('/api/ring/status')['attempt'])
        self.app.stop()
        self.app.start()
        self.assertIsNone(self.app.request('/api/ring/status')['attempt'])
        self.assertEqual((self.app.root / 'practice/review-log.md').read_text().count('\n## '), 1)

    def test_repeated_autosaves_keep_elapsed_time_instead_of_restarting_it(self):
        attempt = self.start()
        # The passage of real time is the behavior under test, not a browser wait.
        for n in range(5):
            time.sleep(.35)
            result = self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': str(n), 'paused': False})
            self.assertTrue(result['ok'], result)
        paused = self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'paused': True})['attempt']
        self.assertGreaterEqual(paused['elapsedSeconds'], 1)
        self.assertLess(paused['remainingSeconds'], 720)
        self.app.stop()
        self.app.start()
        restored = self.app.request('/api/ring/status')['attempt']
        self.assertEqual(restored['elapsedSeconds'], paused['elapsedSeconds'])
        self.assertEqual(restored['remainingSeconds'], paused['remainingSeconds'])

    def test_judge_result_with_a_timeout_cannot_become_a_pass(self):
        self.app.stop()
        stub = self.app.root / 'judge-stub.py'
        stub.write_text('''#!/usr/bin/env python3
import json
print(json.dumps({'compiled':True,'results':[{'test':'001','status':'pass'},{'test':'002','status':'timeout'}], 'summary':{'passed':1,'failed':0,'timedOut':1,'totalMs':1000}}))
''')
        stub.chmod(0o755)
        self.app.judge_bin = stub
        self.app.start()
        attempt = self.start('D04')
        result = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': 'class Solution {};'}))
        self.assertNotEqual(result['feedback']['kind'], 'correct', result)
        self.assertNotEqual(result['feedback']['outcome'], 'pass', result)

    def test_late_draft_save_cannot_reopen_a_finished_attempt(self):
        attempt = self.start()
        self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': self.app.exercises['D01']['expectedOutput']})
        self.assertTrue(self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})['ok'])
        self.assertFalse(self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': 'late response'})['ok'])
        self.assertFalse(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': 'late check'})['ok'])
        self.assertIsNone(self.app.request('/api/ring/status')['attempt'])

    def test_today_moves_to_the_next_untried_diagnostic_after_a_pass(self):
        attempt = self.start()
        self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': self.app.exercises['D01']['expectedOutput']})
        self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        bootstrap = self.app.request('/api/bootstrap')
        self.assertEqual(bootstrap['queue']['top']['id'], 'D01b', bootstrap['queue'])

    def test_show_answer_includes_the_actual_output_and_marks_the_attempt_guided(self):
        attempt = self.start()
        revealed = self.app.finish_job(self.app.request('/api/ring/help', {'attemptId': attempt['id'], 'kind': 'answer'}))
        expected = self.app.exercises['D01']['expectedOutput']
        self.assertIn(expected, revealed.get('reply', ''), revealed)
        checked = self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': expected})
        self.assertTrue(checked['ok'], checked)
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        self.assertIn('Attempt: guided', closed['reviewLogEntry'])

    def test_roadmap_has_future_steps_and_badges_come_from_completed_records(self):
        bootstrap = self.app.request('/api/bootstrap')
        self.assertGreaterEqual(len(bootstrap['roadmap']), 8)
        self.assertEqual(sum(step['state'] == 'Current step' for step in bootstrap['roadmap']), 1)
        self.assertFalse(any(badge['earned'] for badge in bootstrap['achievements']))

    def test_result_retry_after_log_failure_keeps_one_session_and_original_outcome(self):
        attempt = self.start()
        self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': self.app.exercises['D01']['expectedOutput']})
        log = self.app.root / 'practice/review-log.md'
        log.unlink()
        log.mkdir()  # A real write failure, even when tests run with elevated file permissions.
        failed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        self.assertFalse(failed['ok'], failed)
        self.assertEqual(len(list((self.app.root / 'Review sessions').glob('session*.json'))), 1)
        log.rmdir()
        log.write_text('# Review log\n\n')
        self.app.stop()
        self.app.start()
        self.assertTrue(self.app.request('/api/ring/status')['attempt']['savingResult'])
        self.assertFalse(self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': 'late edit'})['ok'])
        retried = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'fail'})
        self.assertTrue(retried['ok'], retried)
        self.assertEqual(retried['summary']['outcome'], 'pass')
        self.assertEqual(len(list((self.app.root / 'Review sessions').glob('session*.json'))), 1)
        self.assertEqual(log.read_text().count('\n## '), 1)

    def test_cancelling_a_code_check_also_stops_the_running_solution(self):
        attempt = self.start('D04')
        pid_file = self.app.root / 'owned-solution.pid'
        source = '#include <fstream>\n#include <unistd.h>\n#include <vector>\n'
        source += 'class Solution { public: std::vector<int> twoSum(std::vector<int>&, int) {'
        source += 'std::ofstream(' + json.dumps(str(pid_file)) + ') << getpid() << std::endl; while (true) { ::pause(); } } };'
        job = self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': source})
        self.assertTrue(job['ok'], job)
        deadline = time.monotonic() + 12
        while time.monotonic() < deadline and not pid_file.exists():
            time.sleep(.03)
        self.assertTrue(pid_file.exists(), self.app.request('/api/assistant/job'))
        pid = int(pid_file.read_text().strip())
        self.app.request('/api/assistant/cancel', {'jobId': job['jobId']})
        gone = False
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            try:
                os.kill(pid, 0)
            except ProcessLookupError:
                gone = True
                break
            time.sleep(.03)
        self.assertTrue(gone, 'The owned solution survived cancellation of its check')

    def test_reading_time_is_checkpointed_without_typing_or_status_requests(self):
        self.start()
        # Deliberately measure the checkpoint interval, with no intervening API calls.
        time.sleep(3.2)
        self.app.stop()
        self.app.start()
        restored = self.app.request('/api/ring/status')['attempt']
        self.assertTrue(restored['paused'])
        self.assertGreaterEqual(restored['elapsedSeconds'], 2)
        self.assertLessEqual(restored['remainingSeconds'], 718)
        self.assertEqual(restored['elapsedSeconds'] + restored['remainingSeconds'], 720)

    def test_queue_top_carries_reason_category_label_and_answer_kind(self):
        top = self.app.request('/api/bootstrap')['queue']['top']
        self.assertEqual(top['id'], 'D01')
        self.assertEqual(top['reasonCategory'], 'stage-anchor')
        self.assertEqual(top['reasonLabel'], 'Next in your current stage')
        self.assertEqual(top['answerKind'], 'output')

    def test_due_review_reason_comes_from_the_review_log(self):
        log = self.app.root / 'practice/review-log.md'
        # C01 has no curated exercise, so its answerKind falls back to explain.
        log.write_text(log.read_text() + review_log_block('C01', '2026-01-01', '2026-01-03'))
        self.app.stop()
        self.app.start()
        top = self.app.request('/api/bootstrap')['queue']['top']
        self.assertEqual(top['id'], 'C01')
        self.assertEqual(top['reasonCategory'], 'due-review')
        self.assertEqual(top['reasonLabel'], 'Due for another review')
        self.assertEqual(top['answerKind'], 'explain')

    def test_roadmap_exposes_stage_fields_and_solid_rule(self):
        bootstrap = self.app.request('/api/bootstrap')
        roadmap = bootstrap['roadmap']
        self.assertEqual(len(roadmap), 10)
        for stage in roadmap:
            for field in ('id', 'title', 'state', 'number', 'anchors', 'readyGate', 'defaultStatus',
                          'details', 'calibrationPrerequisite', 'gateEvaluated'):
                self.assertIn(field, stage, stage)
            self.assertIn(stage['state'], ('Current step', 'Earlier step', 'Up next', 'Optional'))
            self.assertFalse(stage['gateEvaluated'])
        self.assertEqual(sum(stage['state'] == 'Current step' for stage in roadmap), 1)
        current = roadmap[0]
        self.assertEqual(current['title'], 'Starting point')
        self.assertEqual(current['defaultStatus'], 'Current')
        self.assertEqual(current['anchors'], 'D01-D05')
        self.assertTrue(current['readyGate'])
        self.assertIn("C01.1", current['calibrationPrerequisite'])
        self.assertTrue(current['details'])
        self.assertTrue(roadmap[1]['details'])
        self.assertEqual([stage['calibrationPrerequisite'] for stage in roadmap[1:] if stage['calibrationPrerequisite']], [])
        meta = bootstrap['roadmapMeta']
        self.assertTrue(meta['ok'])
        self.assertEqual(meta['currentStage'], '0-diagnostic')
        self.assertEqual(meta['stageNumber'], 0)
        self.assertEqual(meta['stageName'], 'Diagnostic')
        self.assertEqual(meta['calibrationPrerequisite'], current['calibrationPrerequisite'])
        self.assertIn('three', meta['solidRuleSummary'])
        self.assertIn('independent reviews', meta['solidRuleSummary'])

    def test_closed_attempt_keeps_one_answer_excerpt_and_links_history(self):
        attempt = self.start()
        answer = self.app.exercises['D01']['expectedOutput']
        checked = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': answer}))
        self.assertTrue(checked['feedback']['verified'])
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        self.assertTrue(closed['ok'], closed)
        log = (self.app.root / 'practice/review-log.md').read_text()
        self.assertEqual(log.count('; answer:'), 1)
        self.assertEqual(log.count('<!-- dojo-attempt:'), 1)
        self.assertIn('; attempt-id=' + attempt['id'], log)
        row = self.app.request('/api/bootstrap')['history'][0]
        self.assertTrue(row['isBankAttempt'])
        self.assertEqual(row['displayTitle'], self.app.exercises['D01']['title'])
        self.assertIn('answer: ' + ' '.join(answer.split()), row['evidenceExcerpt'])
        self.assertEqual(row['assistanceSummary'], 'none')

    def test_ambiguous_same_day_entries_leave_the_evidence_link_empty(self):
        attempt = self.start()
        self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': self.app.exercises['D01']['expectedOutput']})
        self.assertTrue(self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})['ok'])
        log = self.app.root / 'practice/review-log.md'
        log.write_text(log.read_text() + review_log_block('D01', date.today().isoformat(), '2026-10-21', 'duplicate-entry'))
        row = self.app.request('/api/bootstrap')['history'][0]
        self.assertEqual(row['evidenceExcerpt'], '')
        self.assertEqual(row['assistanceSummary'], '')

    def test_legacy_sessions_get_a_stored_title_and_no_bank_evidence(self):
        generated = self.app.request('/api/generate-test', {'modeType': 'preset', 'presetName': 'Light Review',
                                                            'selectedCategories': ['Arrays & Hashing']})
        self.assertTrue(generated['ok'], generated)
        slugs = [question['slug'] for question in generated['questions']]
        saved = self.app.request('/api/save-session', {'elapsedSeconds': 4,
                                                       'results': [{'slug': slug, 'result': 'solved clean'} for slug in slugs]})
        self.assertTrue(saved['ok'], saved)
        row = self.app.request('/api/bootstrap')['history'][0]
        self.assertFalse(row['isBankAttempt'])
        self.assertEqual(row['displayTitle'], 'Two Sum')
        self.assertEqual(row['evidenceExcerpt'], '')
        self.assertEqual(row['assistanceSummary'], '')
        # An old record whose stored title is only the identifier falls back to mode and count.
        path = self.app.root / 'Review sessions' / row['fileName']
        record = json.loads(path.read_text())
        record['questions'][0]['title'] = record['questions'][0]['slug']
        path.write_text(json.dumps(record))
        self.app.stop()
        self.app.start()
        fallback = self.app.request('/api/bootstrap')['history'][0]
        self.assertEqual(fallback['displayTitle'], 'Light Review · 1 question')


if __name__ == '__main__':
    unittest.main()
